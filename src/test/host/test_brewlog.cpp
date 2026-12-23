#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "clock.hpp"
#include "csv.hpp"
#include "log_file.hpp"
#include "sample_ring.hpp"
#include "spsc_ring.hpp"
#include "trigger.hpp"
#include "unity.h"

using namespace brewlog;

void setUp() {}
void tearDown() {}

static Sample sample(uint32_t t_ms, bool sol1 = false)
{
    Sample s;
    s.t_ms = t_ms;
    s.sol1 = sol1;
    return s;
}

static int count_due(int64_t step_us, int64_t duration_us)
{
    SampleClock clock;
    int n = 0;
    for (int64_t t = 1'000'000; t < 1'000'000 + duration_us; t += step_us) {
        n += clock.due(t);
    }
    return n;
}

static void test_sample_clock()
{
    TEST_ASSERT_INT_WITHIN(1, 200, count_due(10'000, 10'000'000));  // 50 Hz
    TEST_ASSERT_INT_WITHIN(1, 200, count_due(8'333, 10'000'000));   // 60 Hz
    TEST_ASSERT_INT_WITHIN(1, 200, count_due(30'000, 10'000'000));  // no mains

    // 50 Hz with jitter: always every fifth half-wave
    SampleClock clock;
    for (int i = 0; i < 1000; i++) {
        const int64_t jitter = i % 3 * 200;
        TEST_ASSERT_EQUAL(i % 5 == 0, clock.due(5'000'000 + i * 10'000 + jitter));
    }

    // No burst after a pause
    SampleClock late;
    TEST_ASSERT_TRUE(late.due(0));
    TEST_ASSERT_TRUE(late.due(1'000'000));
    TEST_ASSERT_FALSE(late.due(1'010'000));
}

static void test_spsc_ring()
{
    SpscRing<int, 4> ring;
    TEST_ASSERT_FALSE(ring.pop().has_value());
    for (int i = 0; i < 6; i++) {
        ring.push(i);
    }
    TEST_ASSERT_EQUAL(2, ring.dropped());
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL(i, ring.pop().value_or(-1));
    }
    TEST_ASSERT_FALSE(ring.pop().has_value());
}

static void test_spsc_ring_threads()
{
    constexpr int kCount = 200'000;
    static SpscRing<int, 64> ring;
    std::thread writer([] {
        for (int i = 0; i < kCount; i++) {
            ring.push(i);
        }
    });
    int last = -1;
    int received = 0;
    bool ordered = true;
    const auto drain = [&] {
        while (const auto x = ring.pop()) {
            ordered &= *x > last;
            last = *x;
            received++;
        }
    };
    while (received + static_cast<int>(ring.dropped()) < kCount) {
        drain();
    }
    writer.join();
    drain();
    TEST_ASSERT_TRUE(ordered);
    TEST_ASSERT_EQUAL(kCount, received + ring.dropped());
}

static void test_sample_ring()
{
    SampleRing ring;
    Sample s;
    ring.push(sample(1));  // no memory yet
    TEST_ASSERT_EQUAL(0, ring.end());
    TEST_ASSERT_FALSE(ring.read(0, s));

    std::array<Sample, 4> memory;
    ring.init(memory);
    for (uint32_t i = 0; i < 10; i++) {
        ring.push(sample(100 + i));
    }
    TEST_ASSERT_EQUAL(7, ring.begin());
    TEST_ASSERT_EQUAL(10, ring.end());
    TEST_ASSERT_FALSE(ring.read(6, s));
    TEST_ASSERT_TRUE(ring.read(7, s));
    TEST_ASSERT_EQUAL(107, s.t_ms);
    TEST_ASSERT_TRUE(ring.read(9, s));
    TEST_ASSERT_EQUAL(109, s.t_ms);
    TEST_ASSERT_FALSE(ring.read(10, s));
}

// Feeds samples every 50 ms, SOL1 follows from the time.
template <typename Sol1>
static std::vector<Recording> run_trigger(uint32_t samples, Sol1 sol1, uint32_t t0_ms = 0)
{
    BrewTrigger trigger;
    std::vector<Recording> result;
    for (uint32_t i = 0; i < samples; i++) {
        const auto r = trigger.push(i, sample(t0_ms + i * 50, sol1(i * 50)));
        if (r.finished) {
            result.push_back(*r.finished);
        }
    }
    return result;
}

static void test_trigger_one_brew()
{
    const auto brew = [](uint32_t t) { return t >= 20'000 && t < 50'000; };
    // The second start time makes the millisecond counter wrap during the brew.
    for (const uint32_t t0 : {0u, UINT32_MAX - 30'000u}) {
        const auto r = run_trigger(3000, brew, t0);
        TEST_ASSERT_EQUAL(1, r.size());
        TEST_ASSERT_EQUAL(200, r[0].first);                // 10 s
        TEST_ASSERT_EQUAL(80'000 / 50 + 1, r[0].end);      // until 30 s after the end
        TEST_ASSERT_EQUAL_UINT32(t0 + 20'000, r[0].start_ms);
        TEST_ASSERT_EQUAL_UINT32(t0 + 50'000, r[0].stop_ms);
    }
}

static void test_trigger_recording()
{
    BrewTrigger trigger;
    TEST_ASSERT_FALSE(trigger.recording());
    for (uint32_t i = 0; i < 2000; i++) {
        const uint32_t t = i * 50;
        const auto r = trigger.push(i, sample(t, t >= 20'000 && t < 50'000));
        // Without a gap until the recording is handed over
        TEST_ASSERT_EQUAL(t >= 20'000 && t < 80'000, trigger.recording());
        TEST_ASSERT_EQUAL(t == 80'000, r.finished.has_value());
    }
}

static void test_trigger_early_brew()
{
    // Less than 10 s after boot: everything there is
    const auto r = run_trigger(3000, [](uint32_t t) { return t >= 2'000 && t < 5'000; });
    TEST_ASSERT_EQUAL(1, r.size());
    TEST_ASSERT_EQUAL(0, r[0].first);
}

static void test_trigger_next_brew_ends_tail()
{
    const auto r = run_trigger(3000, [](uint32_t t) {
        return (t >= 20'000 && t < 30'000) || (t >= 40'000 && t < 50'000);
    });
    TEST_ASSERT_EQUAL(2, r.size());
    TEST_ASSERT_EQUAL(800, r[0].end);
    TEST_ASSERT_EQUAL(30'000, r[0].stop_ms);
    TEST_ASSERT_EQUAL(600, r[1].first);  // the pre-roll overlaps the first log
    TEST_ASSERT_EQUAL(40'000, r[1].start_ms);
    TEST_ASSERT_EQUAL(80'000 / 50 + 1, r[1].end);
}

static void test_trigger_too_long()
{
    const auto r = run_trigger(16'000, [](uint32_t t) {
        return (t >= 10'000 && t < 500'000) || (t >= 600'000 && t < 610'000);
    });
    TEST_ASSERT_EQUAL(2, r.size());
    TEST_ASSERT_EQUAL(310'000, r[0].stop_ms);
    TEST_ASSERT_EQUAL(310'000 / 50 + 1, r[0].end);
    TEST_ASSERT_EQUAL(600'000, r[1].start_ms);
}

static Sample example()
{
    Sample s = sample(9'500, true);
    s.flow_pulses = 1234;
    s.flow_hz = 2.5f;
    s.probe_c = 93.25f;
    s.halfwaves = 5;
    s.stm32_mask = 0b10101;
    s.pump_mask = 0b11;
    s.zc_mode = 1;
    return s;
}

static constexpr char kCsvHeader[] =
    "t_s,t_ms,flow_pulses,flow_hz,flow_ml_s,pump_power,pump_delay_ms,pump_low_ms,heater_duty_1s,"
    "mains_hz,ntc1_c,puck_c,ntc1_ohm,ntc1_ratio_sd,ntc1_ratio_b,ntc1_plateau_ms,ntc1_age_ms,probe_c,"
    "ef1_duty,ef1_hz,ef1_v,pressure_v,v24_v,zc_raw_hz,zc_raw_duty,heater_delay_ms,sol1,halfwaves,"
    "stm32_mask,ntc1_samples,pump_mask,zc_mode,zc_parity,zc_timeouts\n";

static void test_csv()
{
    std::string out;
    CsvWriter csv{columns(), 10'000, [&](std::string_view text) {
                      out += text;
                      return true;
                  }};
    const Sample s = example();
    TEST_ASSERT_TRUE(csv.row(reinterpret_cast<const std::byte *>(&s)));
    TEST_ASSERT_TRUE(csv.finish());
    const std::string expected =
        std::string(kCsvHeader) + "-0.500,9500,1234,2.500,,,,,,,,,,,,,,93.250,,,,,,,,,1,5,21,0,3,1,0,0\n";
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), out.c_str());
}

static File log_file(uint32_t samples, uint32_t written)
{
    File file{std::tmpfile()};
    FileHeader h;
    h.samples = samples;
    h.start_ms = 1'000;
    h.stop_ms = 2'000;
    config::Params params;
    params.flow_ppml = 2.5f;
    TEST_ASSERT_TRUE(write_header(file.get(), h, meta_json("v1.2", params)));
    for (uint32_t i = 0; i < written; i++) {
        const Sample s = sample(i * 50, i >= 20 && i < 40);
        TEST_ASSERT_EQUAL(1, std::fwrite(&s, sizeof(s), 1, file.get()));
    }
    std::rewind(file.get());
    return file;
}

static void test_file_round_trip()
{
    const File file = log_file(100, 100);
    std::string out;
    int pieces = 0;
    TEST_ASSERT_TRUE(export_csv(file.get(), [&](std::string_view text) {
        out += text;
        pieces++;
        return true;
    }));
    TEST_ASSERT_GREATER_THAN(1, pieces);
    TEST_ASSERT_EQUAL(101, std::ranges::count(out, '\n'));
    TEST_ASSERT_TRUE(out.starts_with(std::string(kCsvHeader) + "-1.000,0,"));
    TEST_ASSERT_TRUE(out.find("\n0.000,1000,") != std::string::npos);
    TEST_ASSERT_TRUE(out.find("\n3.950,4950,") != std::string::npos);

    std::rewind(file.get());
    const auto header = read_header(file.get());
    TEST_ASSERT_TRUE(header.has_value());
    const auto meta = read_meta(file.get(), *header);
    TEST_ASSERT_TRUE(meta.has_value());
    TEST_ASSERT_TRUE(meta->starts_with(R"({"firmware":"v1.2","params":{"cal":{)"));
    TEST_ASSERT_TRUE(meta->find(R"("flow_ppml":2.5)") != std::string::npos);
}

static void test_file_damaged()
{
    const Sink ignore = [](std::string_view) { return true; };
    TEST_ASSERT_FALSE(export_csv(log_file(100, 90).get(), ignore));  // too short

    const File other{std::tmpfile()};
    std::fputs("this is certainly not a brew log file", other.get());
    std::rewind(other.get());
    TEST_ASSERT_FALSE(export_csv(other.get(), ignore));

    TEST_ASSERT_FALSE(export_csv(log_file(100, 100).get(), [](std::string_view) { return false; }));
}

static void test_unix_time()
{
    constexpr int64_t kNow = 1'800'000'000;
    TEST_ASSERT_EQUAL_INT64(kNow - 60, unix_time_of(40'000, kNow, 100'000));
    TEST_ASSERT_EQUAL_INT64(kNow - 60, unix_time_of(UINT32_MAX - 29'999, kNow, 30'000));  // wrapped
    TEST_ASSERT_EQUAL_INT64(0, unix_time_of(40'000, 100, 100'000));  // clock not set
}

static std::optional<std::vector<Column>> parse(const char *text, size_t bytes)
{
    const json::Ptr root{cJSON_Parse(text)};
    return columns_from_json(root.get(), bytes);
}

static void test_other_field_list()
{
    // A file of another firmware version
    const auto c = parse(R"([{"name":"t_ms","type":"u32","decimals":0},
                             {"name":"old","type":"u8","decimals":0},
                             {"name":"x","type":"f32","decimals":1}])", 9);
    TEST_ASSERT_TRUE(c.has_value());
    std::array<std::byte, 9> data;
    const uint32_t t = 1500;
    const float x = 1.25f;
    std::memcpy(&data[0], &t, 4);
    data[4] = std::byte{7};
    std::memcpy(&data[5], &x, 4);
    std::string out;
    CsvWriter csv{*c, 1000, [&](std::string_view text) {
                      out += text;
                      return true;
                  }};
    csv.row(data.data());
    csv.finish();
    TEST_ASSERT_EQUAL_STRING("t_s,t_ms,old,x\n0.500,1500,7,1.2\n", out.c_str());

    TEST_ASSERT_FALSE(parse(R"([{"name":"t_ms","type":"u32","decimals":0}])", 8).has_value());
    TEST_ASSERT_FALSE(parse(R"([{"name":"a","type":"u32","decimals":0}])", 4).has_value());
    TEST_ASSERT_FALSE(parse(R"([{"name":"t_ms","type":"i9","decimals":0}])", 4).has_value());
    TEST_ASSERT_FALSE(parse("[]", 0).has_value());
    TEST_ASSERT_FALSE(parse("nonsense", 4).has_value());

    const auto current = columns_from_json(fields_json().get(), sizeof(Sample));
    TEST_ASSERT_TRUE(current.has_value());
    TEST_ASSERT_EQUAL(fields().size(), current->size());
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_sample_clock);
    RUN_TEST(test_spsc_ring);
    RUN_TEST(test_spsc_ring_threads);
    RUN_TEST(test_sample_ring);
    RUN_TEST(test_trigger_one_brew);
    RUN_TEST(test_trigger_recording);
    RUN_TEST(test_trigger_early_brew);
    RUN_TEST(test_trigger_next_brew_ends_tail);
    RUN_TEST(test_trigger_too_long);
    RUN_TEST(test_csv);
    RUN_TEST(test_file_round_trip);
    RUN_TEST(test_file_damaged);
    RUN_TEST(test_unix_time);
    RUN_TEST(test_other_field_list);
    return UNITY_END();
}
