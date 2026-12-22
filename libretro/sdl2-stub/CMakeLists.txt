# Stands in for SDL2, which src/CMakeLists.txt fetches for the desktop program:
# the libretro core builds nothing that uses it (libretro/CMakeLists.txt).
add_library(SDL2-static INTERFACE)
add_library(SDL2::SDL2-static ALIAS SDL2-static)
