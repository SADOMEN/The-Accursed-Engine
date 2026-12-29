# Made by AI
add_library(accursed_controls STATIC src/controls_menu.cpp src/menu_picture.cpp src/player_settings.cpp)
target_include_directories(accursed_controls PUBLIC include)
target_link_libraries(accursed_controls PUBLIC accursed_input accursed_rendering)
