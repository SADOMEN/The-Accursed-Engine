# Made by AI
add_library(accursed_input STATIC src/input_module.cpp src/keys.cpp src/xinput.cpp)
target_include_directories(accursed_input PUBLIC include)
target_link_libraries(accursed_input PUBLIC accursed_platform PRIVATE xinput)
target_compile_definitions(accursed_input PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)