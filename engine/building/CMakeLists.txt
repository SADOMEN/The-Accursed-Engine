# Made by AI
add_library(accursed_building STATIC src/building_module.cpp)
target_include_directories(accursed_building PUBLIC include)
target_link_libraries(accursed_building PUBLIC accursed_project)
