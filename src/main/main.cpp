#include <cstdlib>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adc_task.hpp"
#include "console_dump.hpp"
#include "ctl.hpp"
#include "led.hpp"
#include "log_store.hpp"
#include "log_task.hpp"
#include "net.hpp"
#include "outputs.hpp"
#include "status_json.hpp"
#include "storage.hpp"
#include "store.hpp"
#include "task_layout.hpp"

namespace {

constexpr char TAG[] = "main";
constexpr uint32_t kHealthPeriodMs = 1000;
constexpr uint32_t kHeartbeatOnMs = 50;
constexpr int64_t kInputTimeoutUs = 1'000'000;
constexpr int kConfirmAfterS = 60;

// Phase 1 has no relay, so the brew itself is the time in which nothing may be disturbed.
bool flash_write_allowed()
{
    return !ctl::inputs().brewing;
}

json::Ptr status()
{
    json::Ptr root = status_json(ctl::inputs());
    // Tells the web UI when there is a new log.
    if (const auto id = brewlog::store::newest()) {
        cJSON_AddNumberToObject(root.get(), "last_log", *id);
    } else {
        cJSON_AddNullToObject(root.get(), "last_log");
    }
    return root;
}

// After an OTA update the bootloader goes back to the previous image at the next reset, unless the
// new one has been confirmed. This needs 60 s without interruption in which the inputs are read
// and the network is up, because without it no further update would be possible.
class ImageConfirmation {
public:
    ImageConfirmation()
    {
        esp_ota_img_states_t state;
        pending_ = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                   state == ESP_OTA_IMG_PENDING_VERIFY;
    }

    // Once per second
    void step()
    {
        if (!pending_) {
            return;
        }
        const ctl::Inputs in = ctl::inputs();
        const bool healthy = esp_timer_get_time() - in.t_us < kInputTimeoutUs &&
                             in.analog.has_value() && net::online();
        healthy_s_ = healthy ? healthy_s_ + 1 : 0;
        if (healthy_s_ >= kConfirmAfterS && flash_write_allowed()) {
            const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "new image confirmed: %s", esp_err_to_name(err));
            pending_ = err != ESP_OK;
        }
    }

private:
    bool pending_ = false;
    int healthy_s_ = 0;
};

void health_task(void *)
{
    ImageConfirmation confirmation;
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        led::set_status(true);
        vTaskDelay(pdMS_TO_TICKS(kHeartbeatOnMs));
        led::set_status(false);
        console_dump_inputs();
        net::poll();
        confirmation.step();
#ifdef ROLLBACK_TEST
        if (esp_timer_get_time() > 10'000'000) {
            ESP_LOGE(TAG, "rollback test image, crashing");
            std::abort();
        }
#endif
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kHealthPeriodMs));
    }
}

}  // namespace

// Called by ESP-IDF, which is C.
extern "C" void app_main()
{
    ESP_ERROR_CHECK(outputs::init_safe());
    ESP_ERROR_CHECK(led::init());

    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "%s %s, IDF %s, partition %s, reset reason %d, PSRAM %u KB", app->project_name,
             app->version, app->idf_ver, esp_ota_get_running_partition()->label,
             static_cast<int>(esp_reset_reason()),
             static_cast<unsigned>(esp_psram_get_size() / 1024));

    // Before the ADC: see net::init().
    ESP_ERROR_CHECK(storage::init_nvs());
    config::init();
    const esp_err_t net_err = net::init();

    ESP_ERROR_CHECK(adc_task::start());
    ESP_ERROR_CHECK(ctl::start());

    // Sensing does not depend on the logs, the network or the web UI, so go on without them. A new
    // image is not confirmed without the network.
    ESP_ERROR_CHECK_WITHOUT_ABORT(storage::mount_littlefs());
    ESP_ERROR_CHECK_WITHOUT_ABORT(log_task::start(flash_write_allowed));
    if (net_err == ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(net::start(
            {flash_write_allowed, log_task::all_stored, status, log_task::latest, log_task::idle}));
    } else {
        ESP_LOGE(TAG, "no network: %s", esp_err_to_name(net_err));
    }

    constexpr auto &t = layout::kHealth;
    const BaseType_t ok = xTaskCreatePinnedToCore(health_task, t.name, t.stack_bytes, nullptr,
                                                  t.priority, nullptr, t.core);
    ESP_ERROR_CHECK(ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
