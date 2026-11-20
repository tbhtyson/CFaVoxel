# CMake generated Testfile for 
# Source directory: /home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/lint
# Build directory: /home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/lint
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[spirv-tools-symbol-exports-SPIRV-Tools-lint]=] "/usr/bin/python3.14" "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/utils/check_symbol_exports.py" "/home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/lint/libSPIRV-Tools-lint.a")
set_tests_properties([=[spirv-tools-symbol-exports-SPIRV-Tools-lint]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;269;add_test;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/lint/CMakeLists.txt;41;spvtools_check_symbol_exports;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/lint/CMakeLists.txt;0;")
