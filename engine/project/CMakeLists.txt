# Made by AI
add_library(accursed_project STATIC
    src/animation_files.cpp
    src/assets.cpp
    src/controls.cpp
    src/face_grids.cpp
    src/game_files.cpp
    src/game_parts.cpp
    src/glow.cpp
    src/importers.cpp
    src/joints.cpp
    src/model.cpp
    src/paint_layers.cpp
    src/project_module.cpp
    src/skin.cpp
    src/smooth.cpp
    src/styles.cpp
    src/text_file.cpp
)
target_include_directories(accursed_project PUBLIC include)
target_link_libraries(accursed_project PUBLIC accursed_ai accursed_animation accursed_audio accursed_blocks accursed_commands accursed_input accursed_physics accursed_platform accursed_rendering accursed_rigging accursed_world)
