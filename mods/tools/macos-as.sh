#!/bin/sh
# The assembler GCC runs on macOS (Apple silicon) for the game and its
# built-in modules (TggGame.cmake) and for mods (TggMod.cmake): it changes
# GCC's assembly and runs the assembler on it.
#
# - GCC names the table of entry pads it writes for -fpatchable-function-entry
#   as it would on ELF, which Apple's assembler refuses. The runtime needs
#   only the pads, so the table (three lines per function) goes.
# - A float converted to an unsigned type becomes what it does on x86-64 and,
#   for the game's conversions to u8 and u16, on the console: converted to a
#   signed integer, keeping its low bits, so a negative value wraps (-91.0 as
#   a u8 is 165). AArch64's fcvtzu would make it 0. Each fcvtzu becomes an
#   fcvtzs: into a general register as a 64-bit conversion with the 32-bit
#   result zero-extended as GCC expects of a W register; in a floating-point
#   register as a conversion of the same size.
for last; do :; done
case "$last" in
*.s)
    perl -i -ne '
        if (/^\s*\.section\s+__patchable_function_entries/) { <>; <>; next }
        s/^(\s*)fcvtzu(\s+)w(\d+),(\s*)([sd]\d+)((?:,\s*#\d+)?)\s*$/$1fcvtzs$2x$3,$4$5$6\n$1mov$2w$3, w$3\n/;
        s/^(\s*)fcvtzu(\s+)(x\d+,\s*[sd]\d+|s\d+,\s*s\d+|d\d+,\s*d\d+)/$1fcvtzs$2$3/;
        print' "$last" || exit 1
    ;;
esac
# The assembler GCC would have run: the next "as" on PATH, else Apple's
here=$(cd "$(dirname "$0")" && pwd)
IFS=:
for dir in $PATH; do
    if [ -x "$dir/as" ] && [ "$(cd "$dir" 2>/dev/null && pwd)" != "$here" ]; then
        exec "$dir/as" "$@"
    fi
done
exec /usr/bin/as "$@"
