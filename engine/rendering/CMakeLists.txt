# Made by AI
add_library(accursed_rendering STATIC
    src/cameras.cpp
    src/mesh.cpp
    src/rendering_module.cpp
    src/${ACCURSED_SYSTEM}_image_file.cpp
    src/${ACCURSED_SYSTEM}_letters.cpp
)
target_include_directories(accursed_rendering PUBLIC include)
target_link_libraries(accursed_rendering PUBLIC accursed_kernel accursed_platform accursed_world)
if(WIN32)
    target_sources(accursed_rendering PRIVATE src/direct3d11_backend.cpp)
    target_link_libraries(accursed_rendering PRIVATE d3d11 dxgi d3dcompiler gdi32 ole32 user32 windowscodecs)
    target_compile_definitions(accursed_rendering PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_sources(accursed_rendering PRIVATE src/opengl_backend.cpp)
    find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
    pkg_check_modules(ACCURSED_PICTURES REQUIRED IMPORTED_TARGET pangocairo libpng)
    find_library(ACCURSED_JPEG NAMES libturbojpeg.a turbojpeg REQUIRED) # not every computer has it, so it goes into the program
    target_link_libraries(accursed_rendering PRIVATE OpenGL::OpenGL OpenGL::EGL PkgConfig::ACCURSED_PICTURES ${ACCURSED_JPEG})
endif()
