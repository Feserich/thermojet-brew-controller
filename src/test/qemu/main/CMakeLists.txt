# The real main component, except for the sensor tasks.
set(MAIN "${CMAKE_CURRENT_LIST_DIR}/../../../main")
idf_component_register(SRCS "${MAIN}/log_task.cpp" "${MAIN}/main.cpp" "${MAIN}/sampler.cpp"
                            "${MAIN}/status_json.cpp" "${MAIN}/storage.cpp" "sensor_stubs.cpp"
                       INCLUDE_DIRS "${MAIN}"
                       PRIV_REQUIRES board_hal brewlog config net sigproc esp_app_format esp_psram esp_system
                                     esp_timer app_update nvs_flash)

littlefs_create_partition_image(littlefs "${MAIN}/../web" FLASH_IN_PROJECT)

if(ROLLBACK_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ROLLBACK_TEST)
endif()
