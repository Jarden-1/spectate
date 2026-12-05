ratcast_add_test(spectate_game_channel_tests
    SOURCES spectate_game_channel_test.cpp ../src/game_channel.h
    LIBS Qt6::Core
)
set_target_properties(spectate_game_channel_tests PROPERTIES AUTOMOC ON)
target_compile_definitions(spectate_game_channel_tests PRIVATE
    SPECTATE_WIRE_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/spectate-wire.json"
)
