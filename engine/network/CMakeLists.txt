# Made by AI
add_library(accursed_network STATIC src/network_module.cpp src/tcp_transport.cpp)
target_include_directories(accursed_network PUBLIC include)
target_link_libraries(accursed_network PUBLIC accursed_creatures accursed_day accursed_gameplay accursed_gestures accursed_holding accursed_interface accursed_looks accursed_processing accursed_project)
if(WIN32)
    target_link_libraries(accursed_network PRIVATE ws2_32)
    target_compile_definitions(accursed_network PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
