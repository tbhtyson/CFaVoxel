# CMake generated Testfile for 
# Source directory: /home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/link
# Build directory: /home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/link
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[spirv-tools-symbol-exports-SPIRV-Tools-link]=] "/usr/bin/python3.14" "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/utils/check_symbol_exports.py" "/home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/link/libSPIRV-Tools-link.a")
set_tests_properties([=[spirv-tools-symbol-exports-SPIRV-Tools-link]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;269;add_test;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/link/CMakeLists.txt;32;spvtools_check_symbol_exports;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/link/CMakeLists.txt;0;")
