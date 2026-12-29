# Made by AI
add_library(accursed_interface STATIC src/interface_module.cpp src/letter_painter.cpp)
target_include_directories(accursed_interface PUBLIC include)
target_link_libraries(accursed_interface PUBLIC accursed_project accursed_controls)
