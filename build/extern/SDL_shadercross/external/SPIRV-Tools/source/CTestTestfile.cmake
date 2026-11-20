# CMake generated Testfile for 
# Source directory: /home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source
# Build directory: /home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[spirv-tools-symbol-exports-SPIRV-Tools-shared]=] "/usr/bin/python3.14" "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/utils/check_symbol_exports.py" "/home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/libSPIRV-Tools-shared.so")
set_tests_properties([=[spirv-tools-symbol-exports-SPIRV-Tools-shared]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;269;add_test;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;336;spvtools_check_symbol_exports;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;346;spirv_tools_default_target_options;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;0;")
add_test([=[spirv-tools-symbol-exports-SPIRV-Tools-static]=] "/usr/bin/python3.14" "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/utils/check_symbol_exports.py" "/home/ticecason750/Projects/cfavoxel/build/extern/SDL_shadercross/external/SPIRV-Tools/source/libSPIRV-Tools.a")
set_tests_properties([=[spirv-tools-symbol-exports-SPIRV-Tools-static]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;269;add_test;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;336;spvtools_check_symbol_exports;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;358;spirv_tools_default_target_options;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/source/CMakeLists.txt;0;")
subdirs("opt")
subdirs("reduce")
subdirs("fuzz")
subdirs("link")
subdirs("lint")
subdirs("diff")
