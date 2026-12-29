# Made by AI
add_library(accursed_captions STATIC src/caption_picture.cpp src/captions_module.cpp)
target_include_directories(accursed_captions PUBLIC include)
target_link_libraries(accursed_captions PUBLIC accursed_audio accursed_input accursed_platform accursed_rendering)
