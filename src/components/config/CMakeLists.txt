# params*.cpp and json.cpp have no ESP-IDF dependencies (except cJSON): also built by src/test/host.
idf_component_register(SRCS "json.cpp" "params.cpp" "params_blob.cpp" "params_json.cpp" "store.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES json esp_common
                       PRIV_REQUIRES board_hal nvs_flash)
