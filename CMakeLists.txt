cmake_minimum_required(VERSION 3.20)
project(CFaVoxel C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Disable unnecessary SDL components to speed up builds
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)

# 1. Vulkan Headers (Kept ONLY so SDL_shadercross can find them)
add_subdirectory(extern/Vulkan-Headers)

# SDL3 (windowing, input, SDL_gpu)
add_subdirectory(extern/SDL)

# SDL_shadercross: SPIR-V -> MSL / HLSL(DXBC/DXIL) at runtime
set(SDLSHADERCROSS_VENDORED ON  CACHE BOOL "" FORCE)  # use external/ submodules
set(SDLSHADERCROSS_STATIC   ON  CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_SHARED   OFF CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_SPIRVCROSS_SHARED OFF CACHE BOOL "" FORCE) #no extra .so/.dll
set(SDLSHADERCROSS_CLI      OFF CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_INSTALL  OFF CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_DXC      OFF CACHE BOOL "" FORCE)  # see note below
add_subdirectory(extern/SDL_shadercross)

# 4. cglm (Math library, pure C)
set(CGLM_STATIC ON CACHE BOOL "" FORCE)
add_subdirectory(extern/cglm)

# 5. stb (Header-only image loading)
add_library(stb INTERFACE)
target_include_directories(stb INTERFACE extern/stb)

# 6. SDL3_net (UDP datagram plumbing under MTP — AI_ROADMAP.md step 1.5 / A.8)
#    BUILD_SHARED_LIBS force is directory-safe here: every other subproject
#    above has already been added, matching our SDL_STATIC preference.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDLNET_SAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/SDL_net)

# Main executable
file(GLOB_RECURSE PROJECT_SOURCES "src/*.c" "src/*.cpp")
add_executable(cfavoxel ${PROJECT_SOURCES})

# Shaders: compile with glslangValidator and embed as C arrays
find_program(GLSLANG glslangValidator REQUIRED)
set(SHADER_GEN_DIR ${CMAKE_BINARY_DIR}/shaders_gen)
file(MAKE_DIRECTORY ${SHADER_GEN_DIR})

file(GLOB SHADER_SRCS CONFIGURE_DEPENDS
     ${CMAKE_SOURCE_DIR}/shaders/*.vert
     ${CMAKE_SOURCE_DIR}/shaders/*.frag
     ${CMAKE_SOURCE_DIR}/shaders/*.comp)

set(SHADER_HEADERS)
foreach(src ${SHADER_SRCS})
    get_filename_component(name ${src} NAME)        # triangle.vert
    string(REPLACE "." "_" var ${name})             # triangle_vert
    set(out ${SHADER_GEN_DIR}/${name}.h)
    add_custom_command(
        OUTPUT  ${out}
        COMMAND ${GLSLANG} -V --target-env vulkan1.0
          --vn ${var}_spv -o ${out} ${src}
        DEPENDS ${src}
        COMMENT "glslangValidator ${name}"
        VERBATIM)
    list(APPEND SHADER_HEADERS ${out})
endforeach()

add_custom_target(shaders DEPENDS ${SHADER_HEADERS})
add_dependencies(cfavoxel shaders)
target_include_directories(cfavoxel PRIVATE ${SHADER_GEN_DIR})

# Notice: No Vulkan, Volk, or VMA linked here!
target_link_libraries(cfavoxel PRIVATE
    SDL3::SDL3-static
    SDL3_shadercross::SDL3_shadercross
    cglm
    stb
    SDL3_net::SDL3_net
)

# Platform-specific linking
if(WIN32)
    # Required for SDL3 static build on Windows via MinGW
    target_link_libraries(cfavoxel PRIVATE gdi32 winmm imm32 setupapi dinput8 uuid dxguid)
    target_link_options(cfavoxel PRIVATE -static-libstdc++ -static-libgcc)
elseif(UNIX AND NOT APPLE)
    target_link_libraries(cfavoxel PRIVATE dl pthread m)
endif()

# Copy compile_commands.json to source directory for clangd/LSP
if(CMAKE_EXPORT_COMPILE_COMMANDS)
    add_custom_command(TARGET cfavoxel POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_BINARY_DIR}/compile_commands.json"
        "${CMAKE_SOURCE_DIR}/compile_commands.json"
    )
endif()
