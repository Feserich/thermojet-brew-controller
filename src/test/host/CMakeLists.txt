# Host tests for the code without ESP-IDF dependencies:
#   cmake -S src/test/host -B build-host && cmake --build build-host && ctest --test-dir build-host
cmake_minimum_required(VERSION 3.16)
project(sage_controller_host_tests C CXX)  # C: Unity

set(CMAKE_CXX_STANDARD 23)  # as ESP-IDF v5.5 (gnu++2b)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

include(FetchContent)
FetchContent_Declare(unity
    GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
    GIT_TAG        cbcd08fa7de711053a3deec6339ee89cad5d2697  # v2.6.1
)
FetchContent_Declare(cjson  # same version as in ESP-IDF v5.5
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG        v1.7.19
    SOURCE_SUBDIR  none  # do not use its CMakeLists.txt
)
FetchContent_MakeAvailable(unity cjson)

add_library(cjson STATIC "${cjson_SOURCE_DIR}/cJSON.c")
target_include_directories(cjson PUBLIC "${cjson_SOURCE_DIR}")

set(COMPONENTS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../components")

# component(<name> <source>...): library from the given sources of a component
function(component name)
    list(TRANSFORM ARGN PREPEND "${COMPONENTS_DIR}/${name}/")
    add_library(${name} STATIC ${ARGN})
    target_include_directories(${name} PUBLIC "${COMPONENTS_DIR}/${name}/include")
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
endfunction()

component(sigproc brew_input.cpp debounce.cpp duty.cpp flow_cal.cpp halfwave.cpp ntc.cpp ntc_map.cpp plateau.cpp pulse.cpp
          zc.cpp)
target_link_libraries(sigproc PUBLIC m)
component(config json.cpp params.cpp params_blob.cpp params_json.cpp)
target_link_libraries(config PUBLIC cjson)
component(brewlog csv.cpp log_file.cpp sample.cpp sample_ring.cpp trigger.cpp)
target_link_libraries(brewlog PUBLIC config)
component(net link_policy.cpp settings.cpp)
target_link_libraries(net PUBLIC cjson)

# The parts of main/ that turn the inputs into samples
add_library(ctl STATIC ../../main/mains_tracker.cpp ../../main/sampler.cpp)
target_include_directories(ctl PUBLIC ../../main "${COMPONENTS_DIR}/board_hal/include")
target_compile_options(ctl PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(ctl PUBLIC sigproc brewlog)

# host_test(<name> <library>...): builds <name>.cpp and registers it with ctest
function(host_test name)
    add_executable(${name} ${name}.cpp)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
    target_link_libraries(${name} PRIVATE unity ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

host_test(test_ntc sigproc)
host_test(test_zc sigproc)
host_test(test_halfwave sigproc)
host_test(test_pulse sigproc)
host_test(test_plateau sigproc)
host_test(test_filters sigproc)
host_test(test_calibration sigproc config)
host_test(test_params config)
host_test(test_settings net config)
host_test(test_link_policy net)
host_test(test_brewlog brewlog)
host_test(test_ctl ctl)
