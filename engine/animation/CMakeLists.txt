# Made by AI
add_library(accursed_animation STATIC src/animation_module.cpp src/clip.cpp src/usual_clips.cpp)
target_include_directories(accursed_animation PUBLIC include)
target_link_libraries(accursed_animation PUBLIC accursed_rigging accursed_world)