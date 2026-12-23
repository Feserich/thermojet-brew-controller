# Everything except log_store.cpp has no ESP-IDF dependencies (except cJSON): also built by
# src/test/host.
idf_component_register(SRCS "csv.cpp" "log_file.cpp" "log_store.cpp" "sample.cpp" "sample_ring.cpp"
                            "trigger.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES config
                       PRIV_REQUIRES esp_timer nvs_flash)
