#include "log_task.hpp"

#include <atomic>
#include <deque>

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "log_store.hpp"
#include "seqlock.hpp"
#include "spsc_ring.hpp"
#include "store.hpp"
#include "task_layout.hpp"
#include "trigger.hpp"

namespace log_task {

namespace {

using brewlog::Sample;

constexpr char TAG[] = "log";
constexpr uint32_t kPeriodMs = 50;

constexpr size_t kQueueSamples = 64;  // 3.2 s, for slow flash operations
// 13 min at 20 Hz. A brew stays here until it can be written, which is after the next one if that
// follows at once: two of the longest recordings.
constexpr size_t kRecentSamples = 16384;
constexpr uint32_t kIdleDivider = 10;           // 20 Hz -> 2 Hz
constexpr size_t kIdleSamples = 30 * 60 * 2 + 1;  // the ring keeps one slot free

struct Pending {
    brewlog::Recording recording;
    config::Params params;  // at the start of the brew
};

constinit bool (*s_flash_write_allowed)() = nullptr;
constinit brewlog::SpscRing<Sample, kQueueSamples> s_queue;
constinit Seqlock<Sample> s_latest;
constinit std::atomic<bool> s_all_stored{true};
constinit brewlog::SampleRing s_recent;
constinit brewlog::SampleRing s_idle;

esp_err_t allocate(brewlog::SampleRing &ring, size_t samples)
{
    auto *memory = static_cast<Sample *>(
        heap_caps_calloc(samples, sizeof(Sample), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    ESP_RETURN_ON_FALSE(memory, ESP_ERR_NO_MEM, TAG, "no memory for %u samples",
                        static_cast<unsigned>(samples));
    ring.init({memory, samples});
    return ESP_OK;
}

class Recorder {
public:
    void add(const Sample &sample)
    {
        s_latest.write(sample);
        const uint32_t index = s_recent.end();
        s_recent.push(sample);
        if (index % kIdleDivider == 0) {
            s_idle.push(sample);
        }

        const auto event = trigger_.push(index, sample);
        if (event.finished) {
            pending_.push_back({*event.finished, params_});
        }
        if (event.started) {
            params_ = config::params();
            ESP_LOGI(TAG, "brew started");
        }
    }

    bool has_work() const { return writer_.active() || !pending_.empty(); }
    bool all_stored() const { return !trigger_.recording() && !has_work(); }

    // Writes to the flash, only a small part per call.
    void write()
    {
        if (!writer_.active()) {
            const Pending next = pending_.front();
            pending_.pop_front();
            writer_.begin(next.recording, s_recent, esp_app_get_description()->version,
                          next.params);
        } else if (writer_.step(s_recent) == brewlog::store::Writer::Result::Done) {
            ESP_LOGI(TAG, "stored log %u", static_cast<unsigned>(writer_.id()));
        }
    }

private:
    brewlog::BrewTrigger trigger_;
    config::Params params_;
    std::deque<Pending> pending_;
    brewlog::store::Writer writer_;
};

void task(void *)
{
    Recorder recorder;
    uint32_t dropped = 0;
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));

    for (;;) {
        esp_task_wdt_reset();
        while (const auto sample = s_queue.pop()) {
            recorder.add(*sample);
        }
        if (const uint32_t now = s_queue.dropped(); now != dropped) {
            ESP_LOGW(TAG, "%u samples lost", static_cast<unsigned>(now - dropped));
            dropped = now;
        }
        if (recorder.has_work() && s_flash_write_allowed()) {
            // A step of the file system can take longer than the watchdog allows, for example when
            // it has to search for free blocks.
            esp_task_wdt_delete(nullptr);
            recorder.write();
            esp_task_wdt_add(nullptr);
        }
        s_all_stored = recorder.all_stored();
        vTaskDelay(pdMS_TO_TICKS(kPeriodMs));
    }
}

}  // namespace

esp_err_t start(bool (*flash_write_allowed)())
{
    s_flash_write_allowed = flash_write_allowed;
    ESP_RETURN_ON_ERROR(allocate(s_recent, kRecentSamples), TAG, "brew buffer");
    ESP_RETURN_ON_ERROR(allocate(s_idle, kIdleSamples), TAG, "idle ring");
    brewlog::store::init();

    constexpr auto &t = layout::kLog;
    const BaseType_t ok = xTaskCreatePinnedToCore(task, t.name, t.stack_bytes, nullptr, t.priority,
                                                  nullptr, t.core);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void push(const Sample &sample)
{
    s_queue.push(sample);
}

bool all_stored()
{
    return s_all_stored;
}

Sample latest()
{
    return s_latest.read();
}

const brewlog::SampleRing &idle()
{
    return s_idle;
}

}  // namespace log_task
