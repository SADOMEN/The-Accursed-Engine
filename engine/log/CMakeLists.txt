# Made by AI
find_package(Threads REQUIRED)
add_library(accursed_log STATIC src/log.cpp src/log_module.cpp src/${ACCURSED_SYSTEM}_watch.cpp)
target_include_directories(accursed_log PUBLIC include)
target_link_libraries(accursed_log PUBLIC accursed_interface accursed_network accursed_saves accursed_project accursed_work PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(accursed_log PRIVATE dbghelp)
    target_compile_definitions(accursed_log PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
