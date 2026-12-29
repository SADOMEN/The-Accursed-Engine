# Made by AI
add_library(accursed_tools STATIC src/tools_module.cpp)
target_include_directories(accursed_tools PUBLIC include)
target_link_libraries(accursed_tools PUBLIC accursed_building accursed_gameplay accursed_interface accursed_project)
