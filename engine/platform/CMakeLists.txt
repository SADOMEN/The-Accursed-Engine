# Made by AI
add_library(accursed_platform STATIC src/windows_platform.cpp)
target_include_directories(accursed_platform PUBLIC include)
target_link_libraries(accursed_platform PUBLIC accursed_kernel PRIVATE cfgmgr32 ole32)
target_compile_definitions(accursed_platform PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
