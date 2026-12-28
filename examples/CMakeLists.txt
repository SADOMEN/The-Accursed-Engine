# Made by AI
add_executable(environments_demo environments_demo.cpp)
target_link_libraries(environments_demo PRIVATE accursed_world)

if(WIN32)
    add_executable(window_demo window_demo.cpp)
    target_link_libraries(window_demo PRIVATE accursed_physics accursed_rendering)
endif()
