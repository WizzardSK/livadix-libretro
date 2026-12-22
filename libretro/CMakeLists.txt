# livadix_libretro: the emulator core of src/ behind the libretro API.
#
#   cmake -S libretro -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --target livadix_libretro
#
# src/CMakeLists.txt is used as it is, for its libraries only: SDL2 is a stub
# and the program and the tests are not built.
cmake_minimum_required(VERSION 3.24)
if(MSVC OR WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
cmake_policy(SET CMP0091 NEW)
project(livadix_libretro LANGUAGES C)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(FETCHCONTENT_SOURCE_DIR_SDL2 "${CMAKE_CURRENT_SOURCE_DIR}/sdl2-stub" CACHE PATH "" FORCE)
add_subdirectory(../src livadix EXCLUDE_FROM_ALL)

file(READ ../src/VERSION LIVADIX_VERSION)
string(STRIP "${LIVADIX_VERSION}" LIVADIX_VERSION)
set(GIT_VERSION "" CACHE STRING "Appended to the version the frontend shows")
add_library(livadix_libretro MODULE libretro.c)
target_compile_features(livadix_libretro PRIVATE c_std_11)
target_compile_definitions(livadix_libretro PRIVATE CORE_VERSION="${LIVADIX_VERSION}${GIT_VERSION}" _CRT_SECURE_NO_WARNINGS)
target_link_libraries(livadix_libretro PRIVATE mc_core)
set_target_properties(livadix_libretro PROPERTIES PREFIX "" OUTPUT_NAME livadix_libretro)
if(NOT MSVC)
    target_compile_options(livadix_libretro PRIVATE -Wall -Wextra)
    if(NOT WIN32 AND NOT APPLE)
        target_link_options(livadix_libretro PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/link.T
                            -Wl,-Bsymbolic -Wl,--no-undefined)
    endif()
endif()
