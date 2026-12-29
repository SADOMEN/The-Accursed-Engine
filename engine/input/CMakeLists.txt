# Made by AI
add_library(accursed_input STATIC src/input_module.cpp src/keys.cpp src/${ACCURSED_SYSTEM}_controllers.cpp)
target_include_directories(accursed_input PUBLIC include)
target_link_libraries(accursed_input PUBLIC accursed_platform)
if(WIN32)
    target_link_libraries(accursed_input PRIVATE xinput)
    target_compile_definitions(accursed_input PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
