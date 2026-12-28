# Made by AI
add_executable(accursed WIN32 main.cpp)
target_link_libraries(accursed PRIVATE accursed_game comdlg32)
target_compile_definitions(accursed PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
