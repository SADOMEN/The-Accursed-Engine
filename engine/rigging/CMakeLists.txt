# Made by AI
add_library(accursed_rigging STATIC src/rig.cpp src/rigging_module.cpp src/soft.cpp)
target_include_directories(accursed_rigging PUBLIC include)
target_link_libraries(accursed_rigging PUBLIC accursed_rendering accursed_world)