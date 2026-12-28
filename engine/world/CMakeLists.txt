# Made by AI
add_library(accursed_world STATIC
    src/default_environments.cpp
    src/environment.cpp
    src/lookups.cpp
    src/scene.cpp
    src/world_module.cpp
)
target_include_directories(accursed_world PUBLIC include)
target_link_libraries(accursed_world PUBLIC accursed_kernel)
