# SPDX-License-Identifier: GPL-3.0-or-later
# Resolves SDL3 for Linux, macOS, and Windows (MinGW / MSVC), setting
# TGG_SDL3_TARGET to SDL3::SDL3 or SDL3::SDL3-static.
include_guard(GLOBAL)
include(FetchContent)

set(TGG_SDL3_VERSION "3.4.20" CACHE STRING "SDL3 version")
set(TGG_SDL3_REF "refs/tags/release-${TGG_SDL3_VERSION}")

if(WIN32)
    # Prebuilt SDL3 with libusb enabled (required by SDL's GameCube WUP-028
    # HIDAPI driver; upstream SDL3-devel-*-mingw.tar.gz is built without libusb).
    set(_tgg_sdl3_url
        "https://github.com/encounter/sdl3-build/releases/download/v${TGG_SDL3_VERSION}/SDL3-windows-amd64.tar.gz")
    message(STATUS "tgg: Fetching prebuilt SDL3 package from ${_tgg_sdl3_url}")
    FetchContent_Declare(tgg_sdl3_prebuilt
        URL "${_tgg_sdl3_url}"
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    FetchContent_MakeAvailable(tgg_sdl3_prebuilt)

    set(_tgg_sdl3_paths
        "${tgg_sdl3_prebuilt_SOURCE_DIR}/cmake"
        "${tgg_sdl3_prebuilt_SOURCE_DIR}/lib/cmake/SDL3"
        "${tgg_sdl3_prebuilt_SOURCE_DIR}")
    file(GLOB _tgg_sdl3_subdirs "${tgg_sdl3_prebuilt_SOURCE_DIR}/SDL3-*")
    foreach(_sd IN LISTS _tgg_sdl3_subdirs)
        list(APPEND _tgg_sdl3_paths "${_sd}/cmake" "${_sd}/lib/cmake/SDL3" "${_sd}")
    endforeach()

    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL ON)
    find_package(SDL3 REQUIRED CONFIG
        PATHS ${_tgg_sdl3_paths}
        NO_DEFAULT_PATH
        NO_CMAKE_FIND_ROOT_PATH)
    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL OFF)
    set(TGG_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "")
else()
    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL ON)
    find_package(SDL3 QUIET)
    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL OFF)
    if(SDL3_FOUND)
        if(APPLE AND TARGET SDL3::SDL3)
            set(TGG_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "")
        elseif(TARGET SDL3::SDL3-static)
            set(TGG_SDL3_TARGET SDL3::SDL3-static CACHE INTERNAL "")
        else()
            set(TGG_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "")
        endif()
        message(STATUS "tgg: Using system SDL3 (${TGG_SDL3_TARGET})")
    else()
        message(STATUS "tgg: Fetching SDL3 ${TGG_SDL3_VERSION} (static)")
        set(SDL_STATIC ON CACHE BOOL "Build SDL3 static library" FORCE)
        set(SDL_SHARED OFF CACHE BOOL "Build SDL3 shared library" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL
            URL "https://github.com/libsdl-org/SDL/archive/${TGG_SDL3_REF}.tar.gz"
            DOWNLOAD_EXTRACT_TIMESTAMP FALSE
            EXCLUDE_FROM_ALL)
        FetchContent_MakeAvailable(SDL)
        set(TGG_SDL3_TARGET SDL3::SDL3-static CACHE INTERNAL "")
    endif()
endif()

function(tgg_copy_runtime_dlls target)
    if(NOT WIN32)
        return()
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
        COMMAND_EXPAND_LISTS)
endfunction()
