idf_component_register(SRCS "adc_task.cpp" "console_dump.cpp" "ctl.cpp" "main.cpp"
                       PRIV_REQUIRES board_hal sigproc esp_app_format esp_psram esp_system esp_timer
                                     app_update)
