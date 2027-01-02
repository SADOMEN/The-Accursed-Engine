# Made by AI
add_library(accursed_mercy STATIC src/mercy_module.cpp)
target_include_directories(accursed_mercy PUBLIC include)
target_link_libraries(accursed_mercy PUBLIC accursed_project PRIVATE accursed_commands accursed_interface accursed_magic accursed_names)
