# Made by AI
add_library(accursed_saves STATIC src/file_storage.cpp src/saves_module.cpp)
target_include_directories(accursed_saves PUBLIC include)
target_link_libraries(accursed_saves PUBLIC accursed_project accursed_work)
