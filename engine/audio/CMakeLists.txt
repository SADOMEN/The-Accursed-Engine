# Made by AI
add_library(accursed_audio STATIC src/audio_module.cpp src/speakers.cpp src/wav.cpp)
target_include_directories(accursed_audio PUBLIC include)
target_link_libraries(accursed_audio PUBLIC accursed_world PRIVATE ole32 xaudio2)
target_compile_definitions(accursed_audio PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
