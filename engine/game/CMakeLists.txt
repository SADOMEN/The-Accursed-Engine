# Made by AI
add_library(accursed_game STATIC src/engine_modules.cpp src/packing.cpp)
target_include_directories(accursed_game PUBLIC include)
target_link_libraries(accursed_game PUBLIC accursed_captions accursed_controls accursed_project accursed_ai accursed_building accursed_console accursed_effects accursed_fluids accursed_gameplay accursed_interface accursed_mainmenu accursed_modding accursed_network accursed_music accursed_saves accursed_sky accursed_work)
if(WIN32)
    target_compile_definitions(accursed_game PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
