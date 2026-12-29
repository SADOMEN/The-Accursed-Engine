# Made by AI
add_library(accursed_skills STATIC src/skills_module.cpp)
target_include_directories(accursed_skills PUBLIC include)
target_link_libraries(accursed_skills PUBLIC accursed_interface accursed_project)
