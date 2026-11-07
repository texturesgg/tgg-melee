# Building on macOS (Apple silicon), in the flake's shell or with Homebrew
# (README.md, macOS). The game needs GCC (its headers use #pragma
# scalar_storage_order, which clang doesn't have), so C is GCC. C++,
# Objective-C and Objective-C++ (aurora, its Metal binding) are clang; both
# compile for the same ABI and link with Apple's linker. The Nix shell names
# its GCC and clang in TGG_MACOS_GCC and TGG_MACOS_CLANG_DIR; without them
# these are Homebrew's GCC and Xcode's clang.
if(DEFINED ENV{TGG_MACOS_GCC})
    set(TGG_MACOS_GCC "$ENV{TGG_MACOS_GCC}" CACHE FILEPATH "")
endif()
find_program(TGG_MACOS_GCC NAMES gcc-15 gcc-16 gcc-14
    HINTS /opt/homebrew/bin /usr/local/bin REQUIRED)
set(_tgg_clang_dir /usr/bin)
if(DEFINED ENV{TGG_MACOS_CLANG_DIR})
    set(_tgg_clang_dir "$ENV{TGG_MACOS_CLANG_DIR}")
endif()
set(CMAKE_C_COMPILER "${TGG_MACOS_GCC}")
set(CMAKE_CXX_COMPILER "${_tgg_clang_dir}/clang++")
set(CMAKE_OBJC_COMPILER "${_tgg_clang_dir}/clang")
set(CMAKE_OBJCXX_COMPILER "${_tgg_clang_dir}/clang++")
# The assembly (the mod runtime's dispatcher) goes through clang's assembler
set(CMAKE_ASM_COMPILER "${_tgg_clang_dir}/clang")

# Homebrew's GCC finds the system headers and libraries only through the
# SDK. It takes the same flags clang does, though its --help doesn't list
# them, which is how CMake would tell.
set(CMAKE_C_SYSROOT_FLAG "-isysroot")
set(CMAKE_C_OSX_DEPLOYMENT_TARGET_FLAG "-mmacosx-version-min=")
if(NOT CMAKE_OSX_SYSROOT AND DEFINED ENV{SDKROOT})
    set(CMAKE_OSX_SYSROOT "$ENV{SDKROOT}" CACHE PATH "")
elseif(NOT CMAKE_OSX_SYSROOT)
    execute_process(COMMAND xcrun --show-sdk-path
        OUTPUT_VARIABLE _tgg_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(CMAKE_OSX_SYSROOT "${_tgg_sdk}" CACHE PATH "")
endif()
if(DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET "$ENV{MACOSX_DEPLOYMENT_TARGET}" CACHE STRING "")
else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
endif()
# Homebrew's libraries (SDL3), outside the Nix shell, which has its own
if(NOT DEFINED ENV{TGG_MACOS_GCC})
    list(APPEND CMAKE_PREFIX_PATH /opt/homebrew)
endif()
# aurora uses std::jthread and std::stop_token, which Xcode's libc++ keeps
# behind its experimental library (the Nix shell's newer libc++ has them)
if(_tgg_clang_dir STREQUAL "/usr/bin")
    string(APPEND CMAKE_CXX_FLAGS_INIT " -fexperimental-library")
    string(APPEND CMAKE_OBJCXX_FLAGS_INIT " -fexperimental-library")
endif()
