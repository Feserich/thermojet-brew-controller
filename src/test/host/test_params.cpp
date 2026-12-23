#include <cmath>
#include <cstring>
#include <set>
#include <vector>

#include "params.hpp"
#include "params_json.hpp"
#include "unity.h"

using namespace config;

void setUp() {}
void tearDown() {}

namespace {

std::vector<std::byte> encoded(const Params &p)
{
    std::vector<std::byte> blob(blob_size());
    TEST_ASSERT_EQUAL(blob.size(), encode(p, blob));
    return blob;
}

json::Ptr parse(const char *text)
{
    return json::Ptr{cJSON_Parse(text)};
}

// To modify a blob: change its entries, then seal() makes count and CRC match again.
uint32_t crc32(const std::byte *data, size_t size)
{
    uint32_t crc = ~0u;
    for (size_t i = 0; i < size; i++) {
        crc ^= std::to_integer<uint32_t>(data[i]);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return ~crc;
}

void seal(std::vector<std::byte> &blob)
{
    const uint16_t count = (blob.size() - kBlobHeaderBytes) / kBlobEntryBytes;
    const uint32_t crc = crc32(&blob[kBlobHeaderBytes], blob.size() - kBlobHeaderBytes);
    std::memcpy(&blob[6], &count, sizeof(count));
    std::memcpy(&blob[8], &crc, sizeof(crc));
}

}  // namespace

static void test_defaults_are_valid()
{
    TEST_ASSERT_TRUE(valid(Params{}));
}

static void test_names_are_unique()
{
    std::set<std::string> names;
    for (const Field &f : fields()) {
        names.insert(std::string(f.group) + "." + std::string(f.name));
        TEST_ASSERT_EQUAL_PTR(&f, find_field(f.group, f.name));
    }
    TEST_ASSERT_EQUAL(fields().size(), names.size());
}

static void test_range_check()
{
    for (const Field &f : fields()) {
        for (const float bad : {f.min - 1.0f, f.max * 1.01f, NAN, INFINITY, -INFINITY}) {
            Params p;
            p.*f.member = bad;
            TEST_ASSERT_FALSE(valid(p));
        }
    }
}

static void test_blob_round_trip()
{
    Params p;
    p.ntc1_beta_k = 3901.25f;
    p.flow_ppml = 1.9f;
    const auto q = decode(encoded(p));
    TEST_ASSERT_TRUE(q.has_value());
    for (const Field &f : fields()) {
        TEST_ASSERT_EQUAL_FLOAT(p.*f.member, (*q).*f.member);
    }
}

static void test_damaged_blob_is_rejected()
{
    const auto good = encoded({});
    for (size_t i = 0; i < good.size(); i++) {
        auto bad = good;
        bad[i] ^= std::byte{0x10};
        TEST_ASSERT_FALSE(decode(bad).has_value());
    }
    for (size_t size = 0; size < good.size(); size++) {
        TEST_ASSERT_FALSE(decode(std::span(good).first(size)).has_value());
    }
}

// A blob of another firmware version: one field unknown, one missing.
static void test_other_firmware_version_keeps_the_common_fields()
{
    Params p;
    p.ntc1_beta_k = 4000.0f;   // first field
    p.flow_ppml = 2.5f;        // last field
    p.probe_vref_v = 3.31f;
    auto blob = encoded(p);
    blob[kBlobHeaderBytes] ^= std::byte{0xFF};      // key of the first field
    blob.resize(blob.size() - kBlobEntryBytes);     // without the last one
    seal(blob);

    const auto q = decode(blob);
    TEST_ASSERT_TRUE(q.has_value());
    TEST_ASSERT_EQUAL_FLOAT(Params{}.ntc1_beta_k, q->ntc1_beta_k);
    TEST_ASSERT_EQUAL_FLOAT(Params{}.flow_ppml, q->flow_ppml);
    TEST_ASSERT_EQUAL_FLOAT(3.31f, q->probe_vref_v);
}

static void test_stored_value_out_of_range_gets_the_default()
{
    auto blob = encoded({});
    const float zero = 0.0f;
    std::memcpy(&blob[kBlobHeaderBytes + 4], &zero, sizeof(zero));
    seal(blob);
    const auto q = decode(blob);
    TEST_ASSERT_TRUE(q.has_value());
    TEST_ASSERT_EQUAL_FLOAT(Params{}.ntc1_beta_k, q->ntc1_beta_k);
}

static void test_json_round_trip_is_exact()
{
    Params p;
    p.probe_vref_v = 3.3012345f;
    p.flow_ppml = 1.0f / 3.0f;
    const auto text = json::print(to_json(p).get());
    const auto q = from_json(parse(text.c_str()).get(), Params{});
    TEST_ASSERT_TRUE(q.has_value());
    for (const Field &f : fields()) {
        TEST_ASSERT_TRUE(p.*f.member == (*q).*f.member);
    }
}

static void test_json_floats_are_short()
{
    const auto text = json::print(to_json(Params{}).get());
    TEST_ASSERT_NOT_NULL(std::strstr(text.c_str(), "\"probe_vref_v\":3.3,"));
}

static void test_partial_json_keeps_the_rest()
{
    Params base;
    base.probe_beta_k = 3900.0f;
    const auto q = from_json(parse(R"({"cal":{"flow_ppml":2}})").get(), base);
    TEST_ASSERT_TRUE(q.has_value());
    TEST_ASSERT_EQUAL_FLOAT(2.0f, q->flow_ppml);
    TEST_ASSERT_EQUAL_FLOAT(3900.0f, q->probe_beta_k);
}

static void test_bad_json_is_rejected()
{
    constexpr const char *bad[] = {
        "not json",
        "[]",
        R"({"cal":1})",
        R"({"cal":{"flow_ppm":2}})",
        R"({"kal":{"flow_ppml":2}})",
        R"({"cal":{"flow_ppml":"2"}})",
        R"({"cal":{"flow_ppml":null}})",
        R"({"cal":{"flow_ppml":1e300}})",
        R"({"cal":{"flow_ppml":2,"ntc1_beta_k":0}})",
    };
    for (const char *text : bad) {
        TEST_ASSERT_FALSE_MESSAGE(from_json(parse(text).get(), Params{}).has_value(), text);
    }
}

static void test_schema_describes_every_field()
{
    const auto schema = schema_json();
    TEST_ASSERT_EQUAL(fields().size(), cJSON_GetArraySize(schema.get()));
    const cJSON *first = cJSON_GetArrayItem(schema.get(), 0);
    TEST_ASSERT_EQUAL_STRING("ntc1_beta_k", cJSON_GetObjectItem(first, "name")->valuestring);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults_are_valid);
    RUN_TEST(test_names_are_unique);
    RUN_TEST(test_range_check);
    RUN_TEST(test_blob_round_trip);
    RUN_TEST(test_damaged_blob_is_rejected);
    RUN_TEST(test_other_firmware_version_keeps_the_common_fields);
    RUN_TEST(test_stored_value_out_of_range_gets_the_default);
    RUN_TEST(test_json_round_trip_is_exact);
    RUN_TEST(test_json_floats_are_short);
    RUN_TEST(test_partial_json_keeps_the_rest);
    RUN_TEST(test_bad_json_is_rejected);
    RUN_TEST(test_schema_describes_every_field);
    return UNITY_END();
}
