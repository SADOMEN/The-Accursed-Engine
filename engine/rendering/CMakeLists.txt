# Made by AI
add_library(accursed_rendering STATIC
    src/cameras.cpp
    src/direct3d11_backend.cpp
    src/image_file.cpp
    src/mesh.cpp
    src/rendering_module.cpp
)
target_include_directories(accursed_rendering PUBLIC include)
target_link_libraries(accursed_rendering
    PUBLIC accursed_kernel accursed_platform accursed_world
    PRIVATE d3d11 dxgi d3dcompiler ole32 windowscodecs
)
target_compile_definitions(accursed_rendering PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
