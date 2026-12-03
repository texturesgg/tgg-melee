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
# Script mods (src/script.cpp, docs/scripts.md): the runtime, the lister and
# the event bridge, on Luau and musl's math from the port's extern/. The port
# links them through tgg_mods; tgg-script, the SDK's tool, is them without
# the game.
add_library(tgg_script STATIC src/script.cpp src/script_list.cpp src/script_events.c)
target_include_directories(tgg_script PUBLIC include src)
target_link_libraries(tgg_script PUBLIC tgg_luau tgg_libm)
set_target_properties(tgg_script PROPERTIES CXX_STANDARD 17 C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(tgg_script PRIVATE -ffp-contract=off -fno-fast-math)
target_link_libraries(tgg_mods PUBLIC tgg_script)

add_executable(tgg-script tools/tgg-script.cpp)
target_link_libraries(tgg-script PRIVATE tgg_script)
set_target_properties(tgg-script PROPERTIES CXX_STANDARD 17)
if(WIN32)
    # One file to run, as the port is: the GNU runtime linked in
    target_link_options(tgg-script PRIVATE -static -static-libgcc -static-libstdc++)
endif()

# What each refusal of a script looks like, and the two classes (tests/scripts/)
set(TGG_SCRIPT_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/scripts)
foreach(t
        "check;test.display;^test.display: display"
        "check;test.mep;^test.mep: display"
        "pack;test.mep;\"class\":\"display\".*\"needs\":\"1\\.2\".*\"sim_writes\":\\[\\]"
        "check;test.mep-sim;tgg\\.status\\.set.*view\\.luau"
        "check;../../examples/script-hud;: display"
        "check;../../examples/script-screen;: display"
        "check;../../examples/script-rule;: gameplay \\(changes fighter_damage"
        "check;../../examples/script-damage-log;: display"
        "check;../../examples/script-mirror;: gameplay \\(changes fighter_input"
        "check;../../examples/script-play-time;: display"
        "check;../../examples/script-one-stock;: display"
        "check;../../examples/script-first-to-3;: gameplay \\(uses tgg.session.random"
        "check;../../examples/script-no-shield;: gameplay \\(changes fighter_input"
        "run;../../examples/script-no-shield;ran 600 frames twice each, the same"
        "check;../../examples/script-moon;: gameplay \\(calls fighter:set_attribute"
        "run;../../examples/script-moon;ran 600 frames twice each, the same"
        "check;../../examples/script-hit-marks;: display"
        "run;../../examples/script-hit-marks;ran 600 frames twice each, the same"
        "check;../../examples/script-blast-zones;: display"
        "check;../../examples/script-slow-fall;: gameplay \\(calls fighter:set_attribute"
        "run;../../examples/script-slow-fall;ran 600 frames twice each, the same"
        "check;test.mode;^test.mode: gameplay \\(uses tgg.session.random"
        "run;../../examples/script-rule;ran 600 frames twice each, the same"
        "run;../../examples/script-damage-log;ran 600 frames twice each, the same"
        "run;../../examples/script-mirror;ran 600 frames twice each, the same"
        "pack;../../examples/script-rule;\"class\":\"gameplay\".*\"needs\":\"1\\.0\".*\"sim_writes\":\\[\"event fighter_damage\"\\]"
        "check;test.gameplay;^test.gameplay: gameplay \\(changes fighter_damage, sim.luau:34\\)"
        "run;test.gameplay;ran 600 frames twice each, the same"
        "run;test.posts;ran 600 frames twice each, the same, state [0-9]+ bytes, 60 posted, 59 given to the view"
        "run;test.busy;took 3001 of the 5000 safepoints a frame has \\(60%\\)\\. That's over half"
        "check;test.f32;warning: sim.luau:7: fighter.x is a 32-bit float, but 0.8 isn't exact in 32 bits\\. Write tgg.f32\\(0.8\\) to compare the way the game does\nwarning: sim.luau:7: tgg.stage.camera_left\\(\\) is a 32-bit float, but -0.1 isn't exact in 32 bits\\. Write tgg.f32\\(-0.1\\) to compare the way the game does\n$"
        "check;test.bytecode;sim.luau isn't source text \\(bytecode is refused\\)"
        "check;test.top-level;sim.luau:7: changes the top-level variable count from a function. In sim scripts, data that changes goes in state"
        "check;test.not-listed;sim.luau:4: tgg is used only as tgg.<name>"
        "check;test.wrong-event;sim.luau:5: fighter:set_percent does nothing in fighter_damage. It works in tick, fighter_spawn, fighter_update, fighter_damaged"
        "run;test.frozen;faulted in tick: .*attempt to modify a readonly table \\(it's frozen. In sim scripts, data that changes goes in state\\)"
        "run;test.budget;faulted in tick: .*over its budget of 5000 safepoints in a logic frame"
        "run;test.memory;faulted in tick: .*not enough memory")
    list(GET t 0 verb)
    list(GET t 1 id)
    list(GET t 2 expect)
    get_filename_component(name "${id}" NAME)
    add_test(NAME script-${verb}-${name} COMMAND tgg-script ${verb} ${TGG_SCRIPT_TESTS}/${id})
    set_tests_properties(script-${verb}-${name} PROPERTIES PASS_REGULAR_EXPRESSION "${expect}")
endforeach()
# The editor's type file (api/tgg.luau): scripts written to it check clean
# under --!strict, and the mistakes it's there for are errors
find_program(TGG_LUAU_LSP luau-lsp)
if(TGG_LUAU_LSP)
    add_test(NAME script-types-right
        COMMAND ${TGG_LUAU_LSP} analyze --platform standard test.gameplay/scripts/sim.luau
            test.gameplay/scripts/util.luau test.reads/scripts/sim.luau
            test.posts/scripts/sim.luau test.posts/scripts/view.luau
            test.mep/scripts/view.luau
        WORKING_DIRECTORY ${TGG_SCRIPT_TESTS})
    foreach(t "field;Key 'press_agee' not found in table 'Landing'"
              "handle;Table type 'Player' not compatible with type 'Fighter'")
        list(GET t 0 what)
        list(GET t 1 expect)
        add_test(NAME script-types-wrong-${what}
            COMMAND ${TGG_LUAU_LSP} analyze --platform standard editor/wrong.luau
            WORKING_DIRECTORY ${TGG_SCRIPT_TESTS})
        set_tests_properties(script-types-wrong-${what} PROPERTIES PASS_REGULAR_EXPRESSION "${expect}")
    endforeach()
    # The templates and examples a script mod starts from
    foreach(template script-rule script-hud script-screen script-damage-log script-mirror
            script-play-time script-one-stock script-first-to-3 script-no-shield script-moon
            script-hit-marks script-blast-zones script-slow-fall)
        add_test(NAME script-types-${template}
            COMMAND ${CMAKE_COMMAND} -D lsp=${TGG_LUAU_LSP}
                -D template=${CMAKE_CURRENT_SOURCE_DIR}/examples/${template}
                -D types=${CMAKE_CURRENT_SOURCE_DIR}/api/tgg.luau
                -D work=${CMAKE_CURRENT_BINARY_DIR}/${template}-types
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/script-template-types.cmake)
    endforeach()
endif()
# The script UCFs against the C ones on every raw stick value (tests/ucf-compare/).
# The C ones are kept in the test as the reference (tests/ucf-compare/reference/);
# the scripts are texturesgg/mods' ucf/ and ucf-legacy/, beside this repository by
# default.
set(TGG_OFFICIAL_MODS "${CMAKE_SOURCE_DIR}/../mods" CACHE PATH
    "a checkout of texturesgg/mods, for the ucf-compare tests")
if(EXISTS "${TGG_OFFICIAL_MODS}/ucf/scripts/sim.luau")
    add_executable(ucf-compare tests/ucf-compare/main.cpp tests/ucf-compare/ucf_c.c
        tests/ucf-compare/ucf_legacy_c.c)
    target_link_libraries(ucf-compare PRIVATE tgg_script)
    # The API headers name the target a mod is built for; this builds none
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ucf-compare-include/tgg/target.h
        "#ifndef TGG_TARGET_H\n#define TGG_TARGET_H\n#define TGG_TARGET \"none\"\n#endif\n")
    target_include_directories(ucf-compare PRIVATE tests/ucf-compare ${CMAKE_CURRENT_BINARY_DIR}/ucf-compare-include)
    set_target_properties(ucf-compare PROPERTIES CXX_STANDARD 17 C_STANDARD 17 C_EXTENSIONS ON)
    target_compile_options(ucf-compare PRIVATE -ffp-contract=off -fno-fast-math)
    if(WIN32)
        target_link_options(ucf-compare PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    add_test(NAME ucf-compare COMMAND ucf-compare ${TGG_OFFICIAL_MODS}/ucf)
    add_test(NAME ucf-compare-legacy COMMAND ucf-compare --legacy ${TGG_OFFICIAL_MODS}/ucf-legacy)
    set_tests_properties(ucf-compare ucf-compare-legacy PROPERTIES PASS_REGULAR_EXPRESSION ", 0 differ")
endif()
# The determinism battery: everything a sim script can compute, into one hash
# that must be the same on Linux, Windows and macOS (CI runs it on all three)
add_test(NAME script-battery COMMAND tgg-script battery ${TGG_SCRIPT_TESTS}/battery.luau
    --expect e0d373815fdb811e)
# Every titled Luau block in docs/ is a complete file checked by tgg-script check
# (native builds only: cross-compiled tgg-script.exe cannot be exec'd by host Python).
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME script-docs COMMAND ${TGG_PYTHON} ${CMAKE_SOURCE_DIR}/scripts/check-doc-scripts.py
        $<TARGET_FILE:tgg-script> ${CMAKE_SOURCE_DIR}/docs)
endif()
set_target_properties(tgg_mods PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)

add_subdirectory(tests)
