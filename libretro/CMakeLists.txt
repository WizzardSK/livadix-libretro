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
# char is signed and floating point is not contracted, as src/ sets it for GCC
# on ARM64; Clang (Android, macOS) needs the same.
if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    add_compile_options(-fsigned-char -ffp-contract=off)
endif()
set(FETCHCONTENT_SOURCE_DIR_SDL2 "${CMAKE_CURRENT_SOURCE_DIR}/sdl2-stub" CACHE PATH "" FORCE)
add_subdirectory(../src livadix EXCLUDE_FROM_ALL)
if(NOT MSVC)
    foreach(library mc_core mc_ppc mc_ppc_jit_tests mc_ppc_cpu_jit_tests mc_ppc_fpu_jit_tests)     # warnings are upstream's compilers', not every NDK's or Xcode's
        target_compile_options(${library} PRIVATE -Wno-error)
    endforeach()
endif()

# CD images as CHD (src/core/chd_image.h).
include(FetchContent)
set(CHDR_WANT_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(libchdr GIT_REPOSITORY https://github.com/rtissera/libchdr.git
    GIT_TAG 93d8c239ff0d4e8d7722985992649fce12d2463b)   # v0.3.0
FetchContent_MakeAvailable(libchdr)
add_library(livadix_chd STATIC chd_image.c)
target_include_directories(livadix_chd PRIVATE ../src/core)
target_link_libraries(livadix_chd PRIVATE chdr-static)
if(MSVC)
    target_compile_definitions(livadix_chd PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_link_libraries(mc_core PRIVATE livadix_chd)
target_compile_definitions(mc_core PRIVATE MC_CHD=1)

file(READ ../src/VERSION LIVADIX_VERSION)
string(STRIP "${LIVADIX_VERSION}" LIVADIX_VERSION)
set(GIT_VERSION "" CACHE STRING "Appended to the version the frontend shows")
add_library(livadix_libretro MODULE libretro.c vfs_file.c ../src/app/shutdown.c)
target_compile_features(livadix_libretro PRIVATE c_std_11)
target_compile_definitions(livadix_libretro PRIVATE CORE_VERSION="${LIVADIX_VERSION}${GIT_VERSION}" _CRT_SECURE_NO_WARNINGS)
target_link_libraries(livadix_libretro PRIVATE mc_core)
set_target_properties(livadix_libretro PROPERTIES PREFIX "" OUTPUT_NAME livadix_libretro)
if(NOT MSVC)
    target_compile_options(livadix_libretro PRIVATE -Wall -Wextra)
    if(APPLE)
        set_target_properties(livadix_libretro PROPERTIES SUFFIX .dylib)
        target_link_options(livadix_libretro PRIVATE -Wl,-exported_symbol,_retro_*)
    elseif(WIN32)
        target_link_options(livadix_libretro PRIVATE -static)     # mingw: no libgcc DLL
    else()
        if(ANDROID)
            set_target_properties(livadix_libretro PROPERTIES OUTPUT_NAME livadix_libretro_android)
            target_link_options(livadix_libretro PRIVATE -Wl,-z,max-page-size=16384)
        endif()
        target_link_options(livadix_libretro PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/link.T
                            -Wl,-Bsymbolic -Wl,--no-undefined)
    endif()
endif()

# Livadix's tests of the PowerPC translator, for the host it was built for
# (a target of this folder: Visual Studio builds no other by name).
add_custom_target(translator_tests)
# and of the disks and the Power Macintosh's sound, which this repository changes
add_dependencies(translator_tests mc_test_scsi_target mc_test_vdisk mc_test_amic mc_ppc_jit_tests mc_ppc_cpu_jit_tests mc_ppc_fpu_jit_tests)
