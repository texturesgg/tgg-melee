# Our patches to Luau 0.746

Vendored from luau-lang/luau tag 0.746 (12a6ba75883272c79b66b59815efef4c574196f6): `Ast`,
`Bytecode`, `Common`, `Compiler`, `VM`, and the licenses. No JIT, no analysis. Each patch is
marked `tgg` in the source. Each one closes a way two machines could disagree in a sim script.

| # | Where | What |
|---|---|---|
| 1 | `Common/include/Luau/TggMath.h` (new), included by `VM/src/lmathlib.cpp`, `lbuiltins.cpp`, `lveclib.cpp`, `lvmexecute.cpp`, `Compiler/src/BuiltinFolding.cpp`, `ConstantFolding.cpp` | `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log2`, `log10`, `pow`, `fmod`, `modf`, `frexp`, `ldexp` go to the port's (musl's, `extern/musl-math`), in the math library, its fastcalls, the interpreter's `POW` and `POWK`, and the compiler's constant folding |
| 2 | `VM/src/lnumutils.h` | `^` (`luai_numpow`) goes to the same `pow`. Number to integer (`luai_num2int`, `num2long`, `num2unsigned`): truncate, then wrap; NaN and anything past 2^63 give 0 |
| 3 | `VM/src/lstrlib.cpp` | `string.format`'s `%c`, `%d`, `%x` use patch 2's conversion; `%e`, `%f`, `%g` print NaN and infinity as Luau's own printer does (finite values: patch 11) |
| 4 | `VM/src/lstate.h`, `lstate.cpp`, `VM/include/lua.h`, `VM/src/lapi.cpp` | A flag per state, `lua_tggsetdeterministic`, for sim states; `lua_tggresettable`, a table emptied to a new one's sizes |
| 5 | `VM/src/ltable.cpp` | In a sim state, a table, function, buffer, userdata or untagged light userdata as a table key is an error (they hash by address); the port's handles, tagged light userdata holding a small number, are allowed |
| 6 | `VM/src/laux.cpp` | In a sim state, `tostring` of a table or function prints no address |
| 8 | `VM/src/lobject.cpp`, `lobject.h`, `lbaselib.cpp` | Strings to integers (`tonumber(s, base)`, hex strings) through one parser of our own, `luaO_tggstrtoull`: Windows' `strtoul` is 32-bit and glibc's takes C23's `0b`. Decimal strings still go to the C library's `strtod`; the battery's hard cases agree on every platform tested |
| 7 | `VM/src/lgc.cpp` | In a sim state, weak tables are strong. The collector paces itself by bytes, not by the clock (`lua_clock` reads 0), in every state |
| 9 | `Bytecode/src/BytecodeBuilder.cpp` | A NaN constant is stored as one pattern: x86 folds `0/0` to a negative NaN, arm64 to a positive one, so the bytecode differed |
| 10 | `Common/include/Luau/TggMath.h` (`tgg_num2i64`, `tgg_num2int`), `VM/src/lbuiltins.cpp`, `VM/src/lvmexecute.cpp`, `VM/src/lmathlib.cpp`, `Compiler/src/BuiltinFolding.cpp` | Number to integer in `math.noise`'s lattice, in the fastcalls (`math.ldexp`, the `bit32` shifts, rotates, `extract` and `replace`, `string.sub`, `byte`, `char`, `table.unpack`, `select`), the table index fast path and the compiler's folding uses patch 2's conversion. They used C's cast, which x86 and arm64 answer differently out of range and for NaN |
| 11 | `VM/src/lstrlib.cpp`, `VM/src/lnumutils.h` (`tgg_luau_fmt_fp`) | `string.format`'s `%e`, `%f`, `%g` (finite values) print through the port's formatter, musl's `fmt_fp` (`extern/musl-math/src/fmt_fp.c`), not the C library's: macOS keeps a trailing zero in some `%g` output (`2.06160e+06`) |
| 12 | `Ast/src/Parser.cpp` | A hex or binary literal near 2^64 (`0xffffffffffffffff`) checked its precision by casting the rounded double back to an integer, out of range, which x86 and arm64 answer differently. Only the linter reads that check |

Not patches, done by the port when it makes a sim state (`mods/src/script.cpp`): no `os`,
`debug`, `coroutine`, `buffer`, `vector` or `integer` libraries; no `math.random`,
`math.randomseed`, `string.pack`, `string.unpack`, `collectgarbage`, `gcinfo`, `getfenv`,
`setfenv`, `newproxy`, `loadstring`.
