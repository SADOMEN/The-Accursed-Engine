# Made by AI
add_library(accursed_mainmenu STATIC src/main_menu.cpp)
target_include_directories(accursed_mainmenu PUBLIC include)
target_link_libraries(accursed_mainmenu PUBLIC accursed_interface accursed_saves accursed_controls accursed_project)
