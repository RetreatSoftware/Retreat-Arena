# The game's own rules: the one library the app calls. It is the project's (Forge writes it once and never again).
# Sources are found by glob so that an optional module's folder (`optional/<module>/`, listed in template.json) that
# Forge leaves out of a project drops out of the build; `src/optional_glue.cpp` is Forge's.
file(GLOB rules_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/optional/*/*.cpp")
list(SORT rules_sources)
retreat_add_library(retreat_game_rules ${rules_sources})
# Optional modules' headers are `optional/<module>/...`.
target_include_directories(retreat_game_rules PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(retreat_game_rules PUBLIC retreat_engine_api retreat_engine_core retreat_engine_netcore
    retreat_engine_physics_app retreat_game_modules)

file(GLOB rules_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/optional/*/tests/*.cpp")
list(SORT rules_tests)
retreat_add_test(retreat_game_rules ${rules_tests})
target_link_libraries(retreat_game_rules_test PRIVATE retreat_engine_input retreat_engine_visuals)
target_include_directories(retreat_game_rules_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_compile_definitions(retreat_game_rules_test PRIVATE RETREAT_GAME_ASSETS="${CMAKE_SOURCE_DIR}/../assets")
