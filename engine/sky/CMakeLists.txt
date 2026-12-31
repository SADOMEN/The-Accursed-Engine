# Made by AI
add_library(accursed_sky STATIC src/sky_module.cpp)
target_include_directories(accursed_sky PUBLIC include)
target_link_libraries(accursed_sky PUBLIC accursed_building accursed_effects PRIVATE accursed_map accursed_network)
