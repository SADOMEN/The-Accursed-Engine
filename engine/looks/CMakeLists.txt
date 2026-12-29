# Made by AI
add_library(accursed_looks STATIC src/looks_module.cpp src/dressing.cpp)
target_include_directories(accursed_looks PUBLIC include)
target_link_libraries(accursed_looks PUBLIC accursed_interface accursed_project PRIVATE accursed_mainmenu)
