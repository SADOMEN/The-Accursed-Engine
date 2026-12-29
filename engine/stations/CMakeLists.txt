# Made by AI
add_library(accursed_stations STATIC src/stations_module.cpp)
target_include_directories(accursed_stations PUBLIC include)
target_link_libraries(accursed_stations PUBLIC accursed_building accursed_gameplay accursed_project)
