# Made by AI
add_library(accursed_dangers STATIC src/dangers_module.cpp)
target_include_directories(accursed_dangers PUBLIC include)
target_link_libraries(accursed_dangers PUBLIC accursed_project PRIVATE accursed_blocks accursed_network accursed_senses)
