# Made by AI
add_library(accursed_fluids STATIC src/fluids_module.cpp)
target_include_directories(accursed_fluids PUBLIC include)
target_link_libraries(accursed_fluids PUBLIC accursed_building)
