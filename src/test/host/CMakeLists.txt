# Host tests for the sigproc and control components:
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
FetchContent_MakeAvailable(unity)

set(COMPONENTS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../components")

file(GLOB SIGPROC_SRCS CONFIGURE_DEPENDS "${COMPONENTS_DIR}/sigproc/*.cpp")
add_library(sigproc STATIC ${SIGPROC_SRCS})
target_include_directories(sigproc PUBLIC "${COMPONENTS_DIR}/sigproc/include")
target_compile_options(sigproc PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(sigproc PUBLIC m)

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
