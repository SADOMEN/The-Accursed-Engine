# Made by AI
add_library(accursed_day STATIC src/day_module.cpp)
target_include_directories(accursed_day PUBLIC include)
target_link_libraries(accursed_day PUBLIC accursed_project)
