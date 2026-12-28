# Made by AI
add_library(accursed_effects STATIC src/effects_module.cpp src/sprites_module.cpp)
target_include_directories(accursed_effects PUBLIC include)
target_link_libraries(accursed_effects PUBLIC accursed_project)
