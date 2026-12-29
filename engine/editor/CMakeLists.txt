# Made by AI
add_library(accursed_editor_parts STATIC src/chain_tools.cpp src/clip_editor.cpp src/game_code.cpp src/game_maker.cpp src/grid_tools.cpp src/mesh_tools.cpp src/model_editor.cpp src/physics_paint.cpp src/rig_layer.cpp src/sculpt_layer.cpp src/sculpt_tools.cpp src/scene_text.cpp src/scene_view.cpp src/scene_build.cpp src/skin_layer.cpp src/skin_tools.cpp src/soft_paint.cpp src/test_view.cpp src/test_world.cpp src/viewport.cpp)
target_include_directories(accursed_editor_parts PUBLIC include)
target_link_libraries(accursed_editor_parts PUBLIC accursed_game)

# Its windows are made with Windows itself. The parts above work on Linux too, and are tested there.
if(NOT WIN32)
    return()
endif()

add_executable(accursed_editor WIN32 app/main.cpp app/code_window.cpp app/scene_window.cpp app/ask_dialog.cpp app/theme.cpp)
target_link_libraries(accursed_editor PRIVATE accursed_editor_parts comctl32 comdlg32 dwmapi ole32 uxtheme)
target_compile_definitions(accursed_editor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)

set_target_properties(accursed_editor PROPERTIES OUTPUT_NAME accursed_engine)

# The editor looks for its base models, and the program that plays games, next to itself.
add_dependencies(accursed_editor accursed)
add_custom_command(TARGET accursed_editor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/base-models $<TARGET_FILE_DIR:accursed_editor>/base-models
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/base-stamps $<TARGET_FILE_DIR:accursed_editor>/base-stamps
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:accursed> $<TARGET_FILE_DIR:accursed_editor>
)
