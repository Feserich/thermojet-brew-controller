# Plain C++, no ESP-IDF dependencies: also built by src/test/host.
idf_component_register(SRCS "brew_input.cpp" "debounce.cpp" "duty.cpp" "flow_cal.cpp" "halfwave.cpp" "ntc.cpp"
                            "ntc_map.cpp" "plateau.cpp" "pulse.cpp" "zc.cpp"
                       INCLUDE_DIRS "include"
                       LDFRAGMENTS "linker.lf")
