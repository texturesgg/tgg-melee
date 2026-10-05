# The mod runtime: loads native C mods from the mods folder and hooks game
# functions for them (README.md). The port marks its game library and
# executable with tgg_mod_game (cmake/TggGame.cmake).
enable_language(ASM)
include(cmake/TggGame.cmake)

# OBJECT, so the runtime functions only mods call always reach the link.
add_library(tgg_mods OBJECT
    src/events.c
    src/hooks.c
    src/loader.c
    src/sha256.c
    src/symtab.c
    src/x86_64.S)
target_include_directories(tgg_mods PUBLIC include src)
target_link_libraries(tgg_mods INTERFACE ${CMAKE_DL_LIBS})
set_target_properties(tgg_mods PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)

add_subdirectory(tests)
