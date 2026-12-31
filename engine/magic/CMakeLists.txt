# Made by AI
add_library(accursed_magic STATIC src/magic_module.cpp src/spell_files.cpp)
target_include_directories(accursed_magic PUBLIC include)
target_link_libraries(accursed_magic PUBLIC accursed_effects accursed_gameplay accursed_interface accursed_project accursed_skills PRIVATE accursed_creatures)
