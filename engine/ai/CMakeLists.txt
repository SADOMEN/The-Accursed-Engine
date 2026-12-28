# Made by AI
add_library(accursed_ai STATIC src/ai_module.cpp)
target_include_directories(accursed_ai PUBLIC include)
target_link_libraries(accursed_ai PUBLIC accursed_kernel accursed_world)
