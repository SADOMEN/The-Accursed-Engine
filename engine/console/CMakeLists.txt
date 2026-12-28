# Made by AI
add_library(accursed_console STATIC src/console_module.cpp)
target_include_directories(accursed_console PUBLIC include)
target_link_libraries(accursed_console PUBLIC accursed_interface accursed_project)
