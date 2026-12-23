# Not named "hal": that would override the ESP-IDF component of the same name.
idf_component_register(SRCS "adc_sampler.cpp" "capture.cpp" "din.cpp" "flow.cpp" "led.cpp" "outputs.cpp"
                            "raw_capture.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_driver_gpio esp_adc sigproc
                       PRIV_REQUIRES esp_driver_gptimer esp_driver_mcpwm esp_driver_pcnt esp_timer)
