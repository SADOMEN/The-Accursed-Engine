# Made by AI
add_library(accursed_creatures STATIC src/creatures_module.cpp)
target_include_directories(accursed_creatures PUBLIC include)
target_link_libraries(accursed_creatures PUBLIC accursed_building)
