# Included after every project() of the static Windows build (through
# CMAKE_PROJECT_INCLUDE, toolchain-mingw64-static.cmake): CMake's Windows
# platform files set the library suffixes to ".dll.a;.a" when a project
# starts, after the toolchain; only static archives may be found.
set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
