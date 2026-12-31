# Made by AI
add_library(accursed_guide STATIC src/guide_module.cpp)
target_include_directories(accursed_guide PUBLIC include)
target_link_libraries(accursed_guide PUBLIC accursed_project PRIVATE accursed_commands accursed_interface)
