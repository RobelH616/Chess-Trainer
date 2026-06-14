# Local Windows toolchain: Zig's bundled clang, installed into .venv (pip install ziglang).
# CI on Linux uses the system GCC/Clang instead and does not use this file.
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(CMAKE_C_COMPILER   "${_root}/tools/zigcc.cmd")
set(CMAKE_CXX_COMPILER "${_root}/tools/zigcxx.cmd")
set(CMAKE_AR           "${_root}/tools/zigar.cmd" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB       "${_root}/tools/zigranlib.cmd" CACHE FILEPATH "" FORCE)
