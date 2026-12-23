# Plain C++, no ESP-IDF dependencies: also built by src/test/host.
idf_component_register(SRCS "debounce.cpp" "duty.cpp" "halfwave.cpp" "ntc.cpp" "plateau.cpp"
                            "pulse.cpp" "zc.cpp"
                       INCLUDE_DIRS "include"
                       LDFRAGMENTS "linker.lf")
