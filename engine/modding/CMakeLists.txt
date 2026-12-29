# Made by AI
add_library(accursed_modding STATIC src/mods.cpp src/native.cpp src/scripts.cpp)
target_include_directories(accursed_modding PUBLIC include)
target_link_libraries(accursed_modding PUBLIC accursed_interface accursed_project PRIVATE ${CMAKE_DL_LIBS})
if(WIN32)
    target_compile_definitions(accursed_modding PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
