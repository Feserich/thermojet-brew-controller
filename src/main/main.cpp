#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adc_task.hpp"
#include "console_dump.hpp"
#include "ctl.hpp"
#include "led.hpp"
#include "outputs.hpp"
#include "task_layout.hpp"

namespace {

constexpr char TAG[] = "main";
constexpr uint32_t kHealthPeriodMs = 1000;
constexpr uint32_t kHeartbeatOnMs = 50;

void health_task(void *)
{
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        led::set_status(true);
        vTaskDelay(pdMS_TO_TICKS(kHeartbeatOnMs));
        led::set_status(false);
        console_dump_inputs();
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

    ESP_ERROR_CHECK(adc_task::start());
    ESP_ERROR_CHECK(ctl::start());

    constexpr auto &t = layout::kHealth;
    const BaseType_t ok = xTaskCreatePinnedToCore(health_task, t.name, t.stack_bytes, nullptr,
                                                  t.priority, nullptr, t.core);
    ESP_ERROR_CHECK(ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
