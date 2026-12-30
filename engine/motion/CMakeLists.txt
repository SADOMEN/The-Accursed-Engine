# Made by AI
add_library(accursed_motion STATIC src/motion_module.cpp)
target_include_directories(accursed_motion PUBLIC include)
target_link_libraries(accursed_motion PUBLIC accursed_machines accursed_network accursed_project accursed_rotation)
