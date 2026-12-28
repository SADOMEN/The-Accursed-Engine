# Made by AI
add_library(accursed_physics STATIC src/physics_module.cpp)
target_include_directories(accursed_physics PUBLIC include)
target_link_libraries(accursed_physics PUBLIC accursed_kernel accursed_world)
