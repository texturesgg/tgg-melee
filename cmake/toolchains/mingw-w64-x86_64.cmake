# Cross-compiling for Windows x86-64 with MinGW-w64 GCC, from Linux
# (`nix develop .#windows`, README.md). The game needs GCC (its headers
# use #pragma scalar_storage_order), so every C and C++ target is built with
# one MinGW GCC toolchain; Dawn, SDL3 and nod are prebuilt DLLs used through
# their C ABIs.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(_tgg_triple x86_64-w64-mingw32)

set(CMAKE_C_COMPILER ${_tgg_triple}-gcc)
set(CMAKE_CXX_COMPILER ${_tgg_triple}-g++)
set(CMAKE_ASM_COMPILER ${_tgg_triple}-gcc)
set(CMAKE_RC_COMPILER ${_tgg_triple}-windres)

# Programs (cmake, cargo, python) come from the host, libraries and headers
# only from the target
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# The tgg-melee cross build's own switches
set(TGG_CROSS_WINDOWS ON CACHE INTERNAL "")

# The host's Nix packages (zstd, SDL3, ...) are Linux libraries: find_package
# and find_library look only under the target root, which is the build's own
# (empty) one, so aurora fetches and builds what the target needs. Packages
# that are Windows binaries (Dawn, SDL3, nod) are found with an explicit path.
set(CMAKE_FIND_ROOT_PATH "${CMAKE_BINARY_DIR}/target-root")
# Nor does pkg-config see the host's .pc files
set(ENV{PKG_CONFIG_PATH} "")
set(ENV{PKG_CONFIG_LIBDIR} "${CMAKE_BINARY_DIR}/target-root/lib/pkgconfig")

# The compiler's thread model is mcf (nixpkgs), which has no pthread.h; the
# host's C code and abseil use winpthreads' header and import library.
if(DEFINED ENV{TGG_MINGW_PTHREADS})
    set(_tgg_pthreads "$ENV{TGG_MINGW_PTHREADS}")
    string(APPEND CMAKE_C_FLAGS_INIT " -isystem ${_tgg_pthreads}/include")
    string(APPEND CMAKE_CXX_FLAGS_INIT " -isystem ${_tgg_pthreads}/include")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -L${_tgg_pthreads}/lib")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " -L${_tgg_pthreads}/lib")
endif()
# Bit-fields are laid out as on Linux (GCC's, not MSVC's, which MinGW GCC
# follows by default): the converter lays out archives with the types from the
# Linux DWARF build, and the game's structs (the Fighter, the save data, the
# match rules) have the same layout everywhere. The game target passes it too,
# so mods built against the SDK get it.
string(APPEND CMAKE_C_FLAGS_INIT " -mno-ms-bitfields")
string(APPEND CMAKE_CXX_FLAGS_INIT " -mno-ms-bitfields")
# MinGW's headers gate WinRT declarations on NTDDI_WIN10_NI, and a second
# definition of IReference<boolean> breaks abseil's time zone code under GCC
string(APPEND CMAKE_C_FLAGS_INIT " -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000006")
string(APPEND CMAKE_CXX_FLAGS_INIT " -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000006")

# ctest runs the cross build's programs (the mod runtime's tests) under Wine
# when it is installed
find_program(TGG_WINE wine NO_CMAKE_FIND_ROOT_PATH)
if(TGG_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR
        "${CMAKE_CURRENT_LIST_DIR}/../../scripts/wine-run.sh;${CMAKE_BINARY_DIR}/wine-prefix")
endif()
