# Made by AI
add_library(accursed_processing STATIC src/processing_module.cpp)
target_include_directories(accursed_processing PUBLIC include)
target_link_libraries(accursed_processing PUBLIC accursed_stations)
