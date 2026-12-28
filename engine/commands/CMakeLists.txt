# Made by AI
add_library(accursed_commands STATIC src/commands_module.cpp)
target_include_directories(accursed_commands PUBLIC include)
target_link_libraries(accursed_commands PUBLIC accursed_kernel accursed_world)
