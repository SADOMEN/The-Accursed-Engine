# Made by AI
add_library(accursed_blocks STATIC
    src/block_colors.cpp
    src/block_grid.cpp
    src/block_group.cpp
    src/block_kinds.cpp
    src/block_turn.cpp
    src/blocks_module.cpp
    src/landscapes.cpp
)
target_include_directories(accursed_blocks PUBLIC include)
target_link_libraries(accursed_blocks PUBLIC accursed_physics accursed_rendering accursed_world)
