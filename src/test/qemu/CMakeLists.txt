# The firmware for QEMU, with stubs for WiFi and the sensor tasks. Built and run by run.py.
cmake_minimum_required(VERSION 3.16)

set(SRC "${CMAKE_CURRENT_LIST_DIR}/../..")
set(SDKCONFIG_DEFAULTS "${SRC}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
# Not the whole directory: `net` comes from components/ here.
set(EXTRA_COMPONENT_DIRS "${SRC}/components/board_hal" "${SRC}/components/config"
                         "${SRC}/components/sigproc")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(sage_controller)  # the same name: OTA refuses images of other projects
