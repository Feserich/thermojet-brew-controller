# The real component, except for wifi.cpp.
set(NET "${CMAKE_CURRENT_LIST_DIR}/../../../../components/net")
idf_component_register(SRCS "${NET}/calibration.cpp" "${NET}/http.cpp" "${NET}/link_policy.cpp" "${NET}/live.cpp"
                            "${NET}/net.cpp" "${NET}/ntp.cpp" "${NET}/ota.cpp" "${NET}/settings.cpp"
                            "${NET}/settings_store.cpp" "wifi_stub.cpp"
                       INCLUDE_DIRS "${NET}/include"
                       PRIV_INCLUDE_DIRS "${NET}"
                       REQUIRES brewlog config
                       PRIV_REQUIRES app_update board_hal bootloader_support esp_app_format esp_eth
                                     esp_event esp_http_server esp_netif esp_timer nvs_flash sigproc
                       EMBED_TXTFILES "${NET}/setup.html")
