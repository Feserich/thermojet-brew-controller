# link_policy.cpp and settings.cpp have no ESP-IDF dependencies: also built by src/test/host.
idf_component_register(SRCS "calibration.cpp" "http.cpp" "link_policy.cpp" "live.cpp" "net.cpp" "ntp.cpp" "ota.cpp"
                            "settings.cpp" "settings_store.cpp" "wifi.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES brewlog config
                       PRIV_REQUIRES app_update board_hal bootloader_support esp_app_format esp_event
                                     esp_http_server esp_netif esp_timer esp_wifi nvs_flash sigproc
                       EMBED_TXTFILES "setup.html")
