idf_component_register(SRCS "adc_task.cpp" "console_dump.cpp" "ctl.cpp" "log_task.cpp" "main.cpp"
                            "mains_tracker.cpp"
                            "sampler.cpp" "status_json.cpp" "storage.cpp"
                       PRIV_REQUIRES board_hal brewlog config net sigproc esp_app_format esp_psram esp_system
                                     esp_timer app_update nvs_flash)

# The web UI is the root directory of the littlefs partition. `idf.py flash` writes the image too
# and thereby erases the brew logs; `idf.py app-flash` and OTA updates keep them.
littlefs_create_partition_image(littlefs ../web FLASH_IN_PROJECT)

# Image that crashes 10 s after boot, for the rollback test (docs/firmware_plan.md §14):
#   idf.py -B build-bad -D ROLLBACK_TEST=1 build
if(ROLLBACK_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ROLLBACK_TEST)
endif()
