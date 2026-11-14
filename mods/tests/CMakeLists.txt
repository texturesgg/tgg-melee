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
#   j-skin:      files only, no library, nothing that affects play: not counted
#   n-stage:     files only, marked as having a file that affects play: counted
#   p-art:       files only; k-events depends on it, so it is counted
#   r-netplay:   its manifest has the removed "netplay" field -> refused whole
#   k-events:    doubles fighter_damage, counts frames
#   l-noevent:   subscribes to an event the game doesn't have -> refused
#   m-answer:    replaces what a built-in module replaces -> refused whole
#   s-sret:      after hook on a function returning a struct through a hidden
#                pointer -> refused whole
#   t-sretrep:   replaces that function -> loads
#   u-inlined:   before hook on a static GCC inlined at one call site -> loads,
#                with a warning
#   v-gone:      before hook on a static GCC inlined at every call site -> refused whole
#   w-imports:   takes a game function in a static initializer and reads, writes and
#                addresses a game variable, through its import object
#   x-identity:  compares a game function with a pointer the game stored: == is false,
#                TGG_GAME_FN is true; passes a callback to the game
#   y-stable:    built for the stable tier, with no game layout -> loads on any
#   o-offers:    offline; offers scripts functions of mixed shapes (assets/script-api.json)
#   q-badapi:    its script-api.json names a function it doesn't export -> refused whole
#   0-core:      replaces answer, keeps state, has an init, loads first (its id
#                sorts first)
add_library(test-game STATIC game.c game2.c)
# The DWARF says which functions return structs in memory or have inlined calls.
target_compile_options(test-game PRIVATE -g)
target_include_directories(test-game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The game's bool, as the port has it (tgg/mod.h checks it).
target_include_directories(test-game BEFORE PUBLIC ${PROJECT_SOURCE_DIR}/host/compat)

add_executable(tgg-mods-test host.c)
target_link_libraries(tgg-mods-test PRIVATE test-game)
tgg_mod_game(test-game tgg-mods-test NAME test)
if(WIN32)
    # The script runtime is C++: link the GNU runtime in so Wine runs it alone
    target_link_options(tgg-mods-test PRIVATE -static -static-libgcc -static-libstdc++)
endif()

set(TGG_MODS_DIR "${CMAKE_CURRENT_BINARY_DIR}/mods")
set(depends_aa-user "\"test.e-core\": \"^1.0\"")
set(depends_f-orphan "\"test.e-core\": \"^1.0\"")
set(class_o-offers ", \"class\": \"offline\"")
set(depends_i-dependent "\"test.b-conflict\": \"*\"")
set(depends_k-events "\"test.p-art\": \"*\"")
# c-layout stands for another layout: its id, before the SDK's force-included
# tgg/game/tier.h records one.
set_source_files_properties(mod_c-layout.c PROPERTIES COMPILE_DEFINITIONS
    "TGG_GAME_LAYOUT_H;TGG_GAME_LAYOUT=\"0000000000000000\"")
foreach(name 0-core a-stack aa-user b-conflict c-layout d-stack e-core f-orphan g-static h-ambiguous
        i-dependent k-events l-noevent m-answer s-sret t-sretrep u-inlined v-gone w-imports
        x-identity y-stable o-offers q-badapi)
    set(manifest "${CMAKE_CURRENT_BINARY_DIR}/manifests/${name}.json")
    # The hooks list holds a string equal to a key the loader reads ("id"),
    # which a sloppy parser would mistake for the key.
    file(WRITE "${manifest}"
        "{\"api\": \"tgg-melee/0\", \"id\": \"test.${name}\", \"version\": \"1.2.0\", "
        "\"depends\": {${depends_${name}}}${class_${name}}, "
        "\"hooks\": {\"before\": [\"id\"]}}\n")
    tgg_add_mod(${name} SOURCES mod_${name}.c MANIFEST "${manifest}")
    add_dependencies(tgg-mods-test tgg-mod-${name})
endforeach()

# What o-offers and q-badapi offer scripts
file(WRITE "${TGG_MODS_DIR}/test.o-offers/assets/script-api.json" [=[
{"functions": [
  {"name": "mixed", "export": "mixed@1", "returns": "int",
   "params": [["a", "int"], ["b", "float"], ["c", "bool"], ["s", "string"]]},
  {"name": "scale", "returns": "float", "params": [["x", "float"], ["by", "int"]]},
  {"name": "pick", "returns": "string", "params": [["i", "int"]]},
  {"name": "note", "params": [["s", "string"]], "doc": "Traces s."}
]}
]=])
# e-core is counted (it has code and no class): what it offers, scripts don't get
file(WRITE "${TGG_MODS_DIR}/test.e-core/assets/script-api.json"
    "{\"functions\": [{\"name\": \"triple\", \"export\": \"triple@1\", \"params\": []}]}\n")
file(WRITE "${TGG_MODS_DIR}/test.q-badapi/assets/script-api.json"
    "{\"functions\": [{\"name\": \"gone\", \"returns\": \"int\", \"params\": []}]}\n")

# A mod of files alone: no library, no layout.
file(WRITE "${TGG_MODS_DIR}/test.j-skin/manifest.json"
    "{\"api\": \"tgg-melee/0\", \"id\": \"test.j-skin\", \"version\": \"1.0.0\"}\n")
file(WRITE "${TGG_MODS_DIR}/test.j-skin/files/Sub/skin.dat" "skin\n")

# More mods of files alone: n-stage, which the test marks as having a file that
# can affect play (the host does that from the disc path), and p-art, which
# k-events depends on.
foreach(name n-stage p-art)
    file(WRITE "${TGG_MODS_DIR}/test.${name}/manifest.json"
        "{\"api\": \"tgg-melee/0\", \"id\": \"test.${name}\", \"version\": \"1.0.0\"}\n")
    file(WRITE "${TGG_MODS_DIR}/test.${name}/files/x.dat" "x\n")
endforeach()

# A manifest that still has the removed "netplay" field is refused.
file(WRITE "${TGG_MODS_DIR}/test.r-netplay/manifest.json"
    "{\"api\": \"tgg-melee/0\", \"id\": \"test.r-netplay\", \"version\": \"1.0.0\", \"netplay\": \"cosmetic\"}\n")

# A folder named by a built-in module's id is refused.
file(WRITE "${TGG_MODS_DIR}/test.builtin/manifest.json"
    "{\"api\": \"tgg-melee/0\", \"id\": \"test.builtin\", \"version\": \"1.0.0\"}\n")

add_test(NAME mods COMMAND tgg-mods-test "${TGG_MODS_DIR}")

# tgg-fnaddr's warning for taking a game function's address: the stand-in mods
# for it only build, and are not loaded by the test above.
#   fa-call:      calls, and passes its own function as a callback -> no site
#   fa-code:      takes an address in code -> 1 site
#   fa-table:     takes two in a static table -> 2 sites
#   fa-compare:   compares with a pointer the game stored -> 1 site
#   fa-silenced:  TGG_GAME_FN -> no site
set(TGG_MODS_DIR "${CMAKE_CURRENT_BINARY_DIR}/fnaddr-mods")
set(names_fa-call)
set(names_fa-code answer)
set(names_fa-table answer plain)
set(names_fa-compare plain)
set(names_fa-silenced)
tgg_fnaddr_tool(fnaddr)
foreach(name fa-call fa-code fa-table fa-compare fa-silenced)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/manifests/${name}.json"
        "{\"api\": \"tgg-melee/0\", \"id\": \"test.${name}\", \"version\": \"1.0.0\"}\n")
    tgg_add_mod(${name} SOURCES mod_${name}.c
        MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/manifests/${name}.json")
    add_test(NAME fnaddr-${name}
        COMMAND ${CMAKE_COMMAND} -D "tool=${fnaddr}"
            -D "object=$<TARGET_OBJECTS:tgg-mod-${name}-objects>"
            -D "names=${names_${name}}" -P "${CMAKE_CURRENT_SOURCE_DIR}/fnaddr.cmake")
endforeach()
