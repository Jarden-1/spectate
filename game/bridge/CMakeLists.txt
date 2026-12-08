add_executable(spectate-game-bridge main.cpp)
target_link_libraries(spectate-game-bridge PRIVATE shell32 advapi32)
target_compile_definitions(spectate-game-bridge PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
ratcast_install_programs(spectate-game-bridge)
