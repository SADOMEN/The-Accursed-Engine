foreach(name kernel_tests world_tests)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE accursed_world)
    add_test(NAME ${name} COMMAND ${name})
endforeach()

add_test(NAME environments_demo COMMAND environments_demo)
