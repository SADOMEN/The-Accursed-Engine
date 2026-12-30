# Made by AI
add_library(accursed_names STATIC src/names_module.cpp)
target_include_directories(accursed_names PUBLIC include)
target_link_libraries(accursed_names PUBLIC accursed_controls accursed_interface accursed_network accursed_project)
