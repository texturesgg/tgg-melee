# The runtime's tests: a stand-in game marked with tgg_mod_game like the
# port's, and these mods built against it:
#   a-stack:     before + after on add_many, replaces mix (calls the
#                original), declares state
#   b-conflict:  before on add_many, also replaces mix -> refused whole
#   c-layout:    built for another game layout -> refused, never loaded
#   d-stack:     before on add_many -> runs after a-stack's before hook
#   aa-user:     depends on e-core and uses its TGG_API -> loads after it,
#                though named first
#   e-core:      provides a TGG_API (core_api.h)
#   f-orphan:    imports what e-core doesn't export -> refused whole
#   g-static:    hooks a static function, writes static data, by file:name
#   h-ambiguous: names a static two files have -> refused whole
#   i-dependent: depends on b-conflict -> refused with it
#   j-skin:      files only, no library
#   k-events:    doubles fighter_damage, counts frames
#   l-noevent:   subscribes to an event the game doesn't have -> refused
#   m-answer:    replaces what a built-in module replaces -> refused whole
# and two built-in modules: test.builtin (builtin_core.c) loads before them, and
# test.off (builtin_off.c) is turned off by its environment variable.
add_library(test-game STATIC game.c game2.c)
target_include_directories(test-game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The game's bool, as the port has it (tgg/mod.h checks it).
target_include_directories(test-game BEFORE PUBLIC ${PROJECT_SOURCE_DIR}/host/compat)

add_executable(tgg-mods-test host.c)
target_link_libraries(tgg-mods-test PRIVATE test-game)
tgg_mod_game(test-game tgg-mods-test NAME test
    BUILTIN ${CMAKE_CURRENT_SOURCE_DIR}/builtin_core.c ${CMAKE_CURRENT_SOURCE_DIR}/builtin_off.c)

set(TGG_MODS_DIR "${CMAKE_CURRENT_BINARY_DIR}/mods")
set(depends_aa-user "\"test.e-core\": \"^1.0\"")
set(depends_f-orphan "\"test.e-core\": \"^1.0\"")
set(depends_i-dependent "\"test.b-conflict\": \"*\"")
foreach(name a-stack aa-user b-conflict c-layout d-stack e-core f-orphan g-static h-ambiguous
        i-dependent k-events l-noevent m-answer)
    set(manifest "${CMAKE_CURRENT_BINARY_DIR}/manifests/${name}.json")
    # The hooks list holds a string equal to a key the loader reads ("id"),
    # which a sloppy parser would mistake for the key.
    file(WRITE "${manifest}"
        "{\"api\": \"tgg-melee/0\", \"id\": \"test.${name}\", \"version\": \"1.2.0\", "
        "\"netplay\": \"gameplay\", \"depends\": {${depends_${name}}}, "
        "\"hooks\": {\"before\": [\"id\"]}}\n")
    tgg_add_mod(${name} SOURCES mod_${name}.c MANIFEST "${manifest}")
    add_dependencies(tgg-mods-test tgg-mod-${name})
endforeach()

# A mod of files alone: no library, no layout.
file(WRITE "${TGG_MODS_DIR}/test.j-skin/manifest.json"
    "{\"api\": \"tgg-melee/0\", \"id\": \"test.j-skin\", \"version\": \"1.0.0\", \"netplay\": \"cosmetic\"}\n")
file(WRITE "${TGG_MODS_DIR}/test.j-skin/files/Sub/skin.dat" "skin\n")

# A folder named by a built-in module's id is refused.
file(WRITE "${TGG_MODS_DIR}/test.builtin/manifest.json"
    "{\"api\": \"tgg-melee/0\", \"id\": \"test.builtin\", \"version\": \"1.0.0\", \"netplay\": \"cosmetic\"}\n")

add_test(NAME mods COMMAND tgg-mods-test "${TGG_MODS_DIR}")
