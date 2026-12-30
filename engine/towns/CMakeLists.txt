# Made by AI
add_library(accursed_towns STATIC src/towns_module.cpp src/town_files.cpp src/room_search.cpp)
target_include_directories(accursed_towns PUBLIC include)
target_link_libraries(accursed_towns PUBLIC accursed_project accursed_blocks PRIVATE accursed_building accursed_interface accursed_network accursed_people)
