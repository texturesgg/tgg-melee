# cmake -P DwarfStamp.cmake -DELF=<melee.elf> -DSTAMP=<file> -DSRC=<game/src>:
# record which DWARF build the types come from. Nix store files all have the
# same timestamp, so the build can't tell a new ELF from the old one by date;
# the stamp holds the ELF's resolved path and is rewritten only when that
# changes, which makes the types export rerun. Also warns when a header under
# SRC is newer than the DWARF build, i.e. the types changed but the ELF wasn't
# rebuilt (`ninja -C build dwarf`).
file(REAL_PATH "${ELF}" resolved)
set(old "")
if(EXISTS "${STAMP}")
    file(READ "${STAMP}" old)
endif()
if(NOT old STREQUAL resolved)
    file(WRITE "${STAMP}" "${resolved}")
endif()
get_filename_component(link_dir "${ELF}" DIRECTORY)
if(IS_SYMLINK "${link_dir}")
    execute_process(COMMAND stat -c %Y "${link_dir}" OUTPUT_VARIABLE built
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND find "${SRC}" -name *.h -newermt "@${built}" -print -quit
                    OUTPUT_VARIABLE newer OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(newer)
        message(WARNING "${newer} is newer than the DWARF build the converter's "
            "types come from; run `ninja -C <build> dwarf` to rebuild it")
    endif()
endif()
