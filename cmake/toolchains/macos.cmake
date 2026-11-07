# Building on macOS (Apple silicon) with Homebrew (README.md, Building on macOS).
# The game needs GCC (its headers use #pragma scalar_storage_order, which
# clang doesn't have), so C is Homebrew's GCC. C++, Objective-C and
# Objective-C++ (aurora, its Metal binding) are Apple clang; both compile
# for the same ABI and link with Apple's linker.
find_program(TGG_MACOS_GCC NAMES gcc-15 gcc-16 gcc-14
    HINTS /opt/homebrew/bin /usr/local/bin REQUIRED)
set(CMAKE_C_COMPILER "${TGG_MACOS_GCC}")
set(CMAKE_CXX_COMPILER /usr/bin/clang++)
set(CMAKE_OBJC_COMPILER /usr/bin/clang)
set(CMAKE_OBJCXX_COMPILER /usr/bin/clang++)
# The assembly (the mod runtime's dispatcher) goes through clang's assembler
set(CMAKE_ASM_COMPILER /usr/bin/clang)

# Homebrew's GCC finds the system headers and libraries only through the
# SDK. It takes the same flags clang does, though its --help doesn't list
# them, which is how CMake would tell.
set(CMAKE_C_SYSROOT_FLAG "-isysroot")
set(CMAKE_C_OSX_DEPLOYMENT_TARGET_FLAG "-mmacosx-version-min=")
if(NOT CMAKE_OSX_SYSROOT)
    execute_process(COMMAND xcrun --show-sdk-path
        OUTPUT_VARIABLE _tgg_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(CMAKE_OSX_SYSROOT "${_tgg_sdk}" CACHE PATH "")
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
# Homebrew's libraries (SDL3)
list(APPEND CMAKE_PREFIX_PATH /opt/homebrew)
# aurora uses std::jthread and std::stop_token, which Apple's libc++ keeps
# behind its experimental library
string(APPEND CMAKE_CXX_FLAGS_INIT " -fexperimental-library")
string(APPEND CMAKE_OBJCXX_FLAGS_INIT " -fexperimental-library")
