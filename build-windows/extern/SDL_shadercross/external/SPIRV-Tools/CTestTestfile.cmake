# CMake generated Testfile for 
# Source directory: /home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools
# Build directory: /home/ticecason750/Projects/cfavoxel/build-windows/extern/SDL_shadercross/external/SPIRV-Tools
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[spirv-tools-copyrights]=] "/usr/bin/python3.14" "utils/check_copyright.py")
set_tests_properties([=[spirv-tools-copyrights]=] PROPERTIES  WORKING_DIRECTORY "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools" _BACKTRACE_TRIPLES "/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;375;add_test;/home/ticecason750/Projects/cfavoxel/extern/SDL_shadercross/external/SPIRV-Tools/CMakeLists.txt;0;")
subdirs("external")
subdirs("source")
subdirs("tools")
subdirs("test")
subdirs("examples")
