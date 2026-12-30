# Made by AI
add_library(accursed_map STATIC src/map_module.cpp)
target_include_directories(accursed_map PUBLIC include)
target_link_libraries(accursed_map PUBLIC accursed_project PRIVATE accursed_building accursed_interface accursed_rigging)
