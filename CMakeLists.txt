cmake_minimum_required(VERSION 3.24)
project(AccursedEngine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /WX /permissive- /utf-8 /EHsc)
else()
    add_compile_options(-Wall -Wextra -Werror)
endif()

add_subdirectory(engine/kernel)
add_subdirectory(engine/world)
add_subdirectory(examples)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
