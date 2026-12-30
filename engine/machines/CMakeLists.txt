# Made by AI
add_library(accursed_machines STATIC src/machines_module.cpp)
target_include_directories(accursed_machines PUBLIC include)
target_link_libraries(accursed_machines PUBLIC accursed_network accursed_project)
