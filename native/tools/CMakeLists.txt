# Console tools for checking the core on a PC (WA_PLATFORM=desktop only).
add_executable(wa_cli wa_cli.cpp)
target_link_libraries(wa_cli PRIVATE WaCore)
