# Made by AI
add_library(accursed_travel STATIC src/travel_module.cpp)
target_include_directories(accursed_travel PUBLIC include)
target_link_libraries(accursed_travel PUBLIC accursed_blocks accursed_commands accursed_physics accursed_project)
