# Made by AI
add_library(accursed_belts STATIC src/belts_module.cpp)
target_include_directories(accursed_belts PUBLIC include)
target_link_libraries(accursed_belts PUBLIC accursed_machines accursed_network accursed_processing accursed_project)
