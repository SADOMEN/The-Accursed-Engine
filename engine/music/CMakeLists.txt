# Made by AI
add_library(accursed_music STATIC src/music_module.cpp)
target_include_directories(accursed_music PUBLIC include)
target_link_libraries(accursed_music PUBLIC accursed_project)
