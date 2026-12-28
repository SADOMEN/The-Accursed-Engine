# Made by AI
add_library(accursed_gameplay STATIC src/gameplay_module.cpp)
target_include_directories(accursed_gameplay PUBLIC include)
target_link_libraries(accursed_gameplay PUBLIC accursed_interface accursed_project)
