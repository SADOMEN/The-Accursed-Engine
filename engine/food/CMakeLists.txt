# Made by AI
add_library(accursed_food STATIC src/food_module.cpp)
target_include_directories(accursed_food PUBLIC include)
target_link_libraries(accursed_food PUBLIC accursed_gameplay accursed_interface accursed_project)
