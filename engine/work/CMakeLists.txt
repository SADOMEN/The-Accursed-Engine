# Made by AI
find_package(Threads REQUIRED)
add_library(accursed_work STATIC src/work_module.cpp)
target_include_directories(accursed_work PUBLIC include)
target_link_libraries(accursed_work PUBLIC accursed_kernel PRIVATE Threads::Threads)
