# The mod runtime: loads native C mods from the mods folder and hooks game
# functions for them (README.md). The port marks its game library and
# executable with tgg_mod_game (cmake/TggGame.cmake).
enable_language(ASM)
include(cmake/TggGame.cmake)

# The core (src/) holds every rule; one backend per platform (src/<backend>/)
# answers src/platform.h, and src/arch/ holds what the processor decides.
if(WIN32)
    set(TGG_MODS_BACKEND windows)
elseif(APPLE)
    set(TGG_MODS_BACKEND macos)
else()
    set(TGG_MODS_BACKEND linux)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(TGG_MODS_ARCH x86_64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$" AND TGG_MODS_BACKEND STREQUAL macos)
    set(TGG_MODS_ARCH aarch64)
else()
    message(FATAL_ERROR "The mod runtime has no dispatcher for ${CMAKE_SYSTEM_PROCESSOR} "
        "on ${CMAKE_SYSTEM_NAME}")
endif()

# OBJECT, so the runtime functions only mods call always reach the link.
add_library(tgg_mods OBJECT
    src/events.c
    src/hooks.c
    src/loader.c
    src/sha256.c
    src/symtab.c
    src/arch/${TGG_MODS_ARCH}.c)
if(TGG_MODS_BACKEND STREQUAL linux)
    target_sources(tgg_mods PRIVATE
        src/linux/elf.c
        src/linux/os.c
        src/linux/sysv_x86_64.S)
elseif(TGG_MODS_BACKEND STREQUAL windows)
    target_sources(tgg_mods PRIVATE
        src/windows/pe.c
        src/windows/os.c
        src/windows/win64_x86_64.S)
elseif(TGG_MODS_BACKEND STREQUAL macos)
    target_sources(tgg_mods PRIVATE
        src/macos/macho.c
        src/macos/os.c
        src/macos/apple_arm64.S)
endif()
target_include_directories(tgg_mods PUBLIC include src)
target_include_directories(tgg_mods PRIVATE src/${TGG_MODS_BACKEND})
target_link_libraries(tgg_mods INTERFACE ${CMAKE_DL_LIBS})
set_target_properties(tgg_mods PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)

add_subdirectory(tests)
