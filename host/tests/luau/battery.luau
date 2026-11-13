--!nocheck
-- The Luau spike's battery (tgg-melee-goals/luau-plan.md, step 0): everything
-- a sim script can compute, over a few million generated inputs, into one
-- hash (emit). `tgg-melee --luau-battery` runs it in a sim state; the hash
-- must be the same on Linux x86-64, Windows x86-64 and macOS arm64.

local N = tonumber(ARG) or 200000

-- Park-Miller: exact in doubles (48271 * 2^31 < 2^53)
local seed = 12345
local function rand()
	seed = (48271 * seed) % 2147483647
	return seed
end

local specials = {
	0, -0, 1, -1, 0.5, -0.5, 1 / 3, 2 / 3, 0.1, 0.2, 0.3, 1e-300, -1e-300, 5e-324, -5e-324, 2.2250738585072014e-308,
	1e300, -1e300, 1.7976931348623157e308, math.huge, -math.huge, 0 / 0, -(0 / 0),
	2 ^ 31 - 1, 2 ^ 31, 2 ^ 31 + 0.5, -2 ^ 31, -2 ^ 31 - 1, 2 ^ 32 - 1, 2 ^ 32, 2 ^ 32 + 1, -2 ^ 32,
	2 ^ 52, 2 ^ 53, 2 ^ 53 + 2, 2 ^ 63, -2 ^ 63, 2 ^ 64, -2 ^ 64, 1e19, -1e19, 1e20,
	3.5, -3.5, 2.5, -2.5, 0.49999999999999994, 4503599627370495.5, 80, 127, -128, 0.0125, 0.609375, 0.8,
	math.pi, -math.pi, math.pi / 2, 1e-7, 100, 1000, 65535, 65536,
}

-- A value from one draw: a mantissa and an exponent spread over the doubles
-- a game script meets, sometimes a special
local function value()
	local r = rand()
	if r % 16 == 0 then
		return specials[(r // 16) % #specials + 1]
	end
	local m = rand() / 2147483647
	local e = (r // 16) % 80 - 40
	local v = m * 2 ^ e
	if r % 3 == 0 then
		v = -v
	end
	if r % 5 == 0 then
		v = math.floor(v * 1000) -- whole numbers, which bit32 and indexes see
	end
	return v
end

local function try(f, ...)
	local ok, a, b = pcall(f, ...)
	if ok then
		emit(a, b)
	else
		emit("error", a)
	end
end

say(`{N} rounds`)

-- Arithmetic, the math library and conversions
for i = 1, N do
	local a, b = value(), value()
	emit(a + b, a - b, a * b, a / b, a % b, a // b, -a)
	emit(a < b, a <= b, a == b)
	emit(math.floor(a), math.ceil(a), math.abs(a), math.sqrt(a), math.fmod(a, b), math.modf(a))
	emit(math.frexp(a))
	emit(math.ldexp(a, b % 64))
	emit(math.sin(a), math.cos(a), math.tan(a), math.asin(a % 1), math.acos(a % 1), math.atan(a), math.atan2(a, b))
	emit(math.sinh(a % 30), math.cosh(a % 30), math.tanh(a))
	emit(math.exp(a % 100), math.log(a), math.log(a, 2), math.log(a, 10), math.log(a, b), math.log10(a))
	emit(a ^ b, a ^ 2, a ^ 3, a ^ -1, a ^ 0.5, 2 ^ (b % 70), a ^ (b % 1))
	emit(math.min(a, b), math.max(a, b), math.sign(a), math.round(a), math.clamp(a, -1, 1))
	emit(math.noise(a % 1000, b % 1000, (a * b) % 1000))
	emit(tgg.f32(a), tgg.f32(a) * tgg.f32(b))
	-- number to integer, at the edges: called directly (the interpreter's
	-- fastcalls) with arguments that can't raise, and through try (the C
	-- functions)
	emit(bit32.band(a, b), bit32.bor(a), bit32.bxor(a, b, 0xffff), bit32.bnot(a), bit32.btest(a, b))
	emit(bit32.lshift(a, b % 40), bit32.rshift(a, b % 40), bit32.arshift(a, b % 40), bit32.lrotate(a, b), bit32.rrotate(a, b))
	emit(bit32.extract(a, b % 31, 1), bit32.replace(a, b, b % 31), bit32.countlz(a), bit32.countrz(a), bit32.byteswap(a))
	emit(string.sub("abcdefghijklmnop", a, b), string.byte("abcdef", a, b), string.char(a % 255), select("#", table.unpack({ 1, 2, 3 }, 1, b % 3)))
	try(bit32.band, a, b)
	try(bit32.bor, a)
	try(bit32.bxor, a, b, 0xffff)
	try(bit32.bnot, a)
	try(bit32.lshift, a, b % 40)
	try(bit32.rshift, a, b % 40)
	try(bit32.arshift, a, b % 40)
	try(bit32.lrotate, a, b)
	try(bit32.extract, a, b % 32, 1)
	try(bit32.countlz, a)
	try(bit32.byteswap, a)
	-- text from numbers, and back
	local s = tostring(a)
	emit(s, tonumber(s))
	try(string.format, "%d %i", a, b)
	try(string.format, "%x %X %o %u", a, a, a, a)
	try(string.format, "%5.2f %.3f %f", a, b, a)
	try(string.format, "%g %.17g %G", a, a, b)
	try(string.format, "%e %.10E", a, b)
	try(string.format, "%c", a % 256)
	try(string.format, "%q %s", a, b)
	try(string.format, "%10.4s|%-6d|%+d|% d|%05d", tostring(a), b, a, b, a)
	-- numbers as indexes and counts
	try(string.sub, "abcdefghijklmnop", a, b)
	try(string.rep, "x", a % 8)
	try(string.char, a % 256, b % 256)
	try(string.byte, "abcdef", a, b)
	try(utf8.char, a % 0x10ffff)
end

-- Number parsing
for _, s in
	{
		"0x1p4", "1e309", " 12 ", "12a", "0x", "0x10", "1e-400", "-0", ".5", "5.", "1_000", "0b101", "inf", "nan",
		"  -0x7fffffff  ", "9007199254740993", "1.0000000000000002", "4.9406564584124654e-324", "",
		"0x1ffffffff", "0xffffffffffffffff", "0x10000000000000000", "-0x1", "0xFFFFFFFF", "+0x10",
		-- decimal strings that are hard to round correctly (ties, boundaries)
		"2.2250738585072011e-308", "2.2250738585072012e-308", "9007199254740992.9999999999",
		"1.00000000000000011102230246251565404236316680908203125",
		"1.00000000000000011102230246251565404236316680908203126", "0.1", "0.3",
		"123456789012345678901234567890", "7.038531e-26", "8.98846567431158e307", "1.7976931348623157e308",
		"1.7976931348623158e308", "1.7976931348623159e308", "2.4703282292062327e-324",
		"2.4703282292062328e-324", "1e23", "8.533e+68", "4.1006e-184", "9.998e+307", "9.9538452227e-280",
		"6.47660115e-260", "7.4e+47", "5.92e+48", "7.35e+66", "8.32116e+55", "0.500000000000000166533453693773481063544750213623046875",
		"3.518437208883201171875e13", "62.5364939768271845828", "8.10109172351e-10", "1.50000000000000011102230246251565404236316680908203125",
		"9007199254740993.0000000000000000000000000000000001", "0x1.8p1", "1e-7", "1E+2", "  1e2  ",
	}
do
	emit(s, tonumber(s), tonumber(s, 16), tonumber(s, 2), tonumber(s, 36))
end

-- Constants the compiler folds, with its patched math
emit(math.sin(1), math.cos(2), math.exp(1), math.log(10), 2 ^ 0.5, 10 ^ -2, 3 ^ 40, 2 ^ 1000, 0 / 0, -(0 / 0))
emit(math.atan2(1, 2), math.log(8, 2), math.log(1000, 10), math.pow and math.pow(2, 0.25) or "no pow")
emit(1e308 * 10, -1e308 * 10, 1 / 0, -1 / 0, 0 * -1, 5 // 0, -5 // 0, 5 % 0, 5 % math.huge, -5 % math.huge)
-- and out of integer range, which C's casts answer differently on x86 and arm64
emit(bit32.band(1e20), bit32.band(-1e20), bit32.band(0 / 0), bit32.bor(2 ^ 63), bit32.bnot(-2 ^ 63), bit32.bxor(1e300, 1))
emit(bit32.lshift(1, 1e10), bit32.rshift(-1, -1e10), bit32.arshift(-1, 0 / 0), bit32.lrotate(1, 1e20), bit32.rrotate(1, -1e20))
emit(bit32.extract(-1, 0 / 0, 1), bit32.replace(0, 1, 0 / 0), math.ldexp(1, 0 / 0), math.ldexp(1, 1e10), math.ldexp(1, -1e10))
emit(string.char(2 ^ 32 + 65), string.byte("abc", 0 / 0), string.sub("abcdef", 0 / 0, 1e10), string.sub("abcdef", -1e10, 2 ^ 40))

-- Tables: building, deleting and iterating, with every kind of key a sim
-- script can use
for round = 1, N // 200 do
	local t = {}
	for i = 1, 64 do
		local r = rand()
		local kind = r % 5
		local key
		if kind == 0 then
			key = `k{r % 97}`
		elseif kind == 1 then
			key = r % 50
		elseif kind == 2 then
			key = (r % 1000) / 8
		elseif kind == 3 then
			key = r % 2 == 0
		else
			key = -(r % 300)
		end
		if rand() % 4 == 0 then
			t[key] = nil
		else
			t[key] = i
		end
	end
	for k, v in t do
		emit(k, v)
	end
	for k, v in pairs(t) do
		emit(k, v)
	end
	local list = {}
	for i = 1, 40 do
		table.insert(list, (rand() % 2000) / 7)
	end
	table.insert(list, 3, -1)
	table.remove(list, 7)
	table.sort(list)
	emit(table.concat(list, ","))
	table.sort(list, function(x, y)
		return x % 13 < y % 13
	end)
	for i, v in ipairs(list) do
		emit(i, v)
	end
	emit(#list, select("#", table.unpack(list)), next(t))
	local moved = table.move(list, 1, 10, 5, {})
	emit(#moved, table.find(list, list[3]))
	t = table.clone(t)
	for k in t do
		emit(k)
	end
end

-- Strings
for i = 1, N // 100 do
	local s = string.rep(string.char(65 + rand() % 26, 97 + rand() % 26, 48 + rand() % 10, 32), 1 + rand() % 20)
	emit(s:upper(), s:lower(), s:reverse(), #s, s:find("%d+"), s:match("(%a+)%s"))
	emit(s:gsub("%d", function(d)
		return d * 2
	end))
	for w in s:gmatch("%S+") do
		emit(w)
	end
	emit(s:split(" "))
	emit(string.format("%q", s))
end

-- Every byte through the pattern classes and case changes, which use the C
-- library's character tables
for c = 0, 255 do
	local ch = string.char(c)
	emit(c, ch:find("%a"), ch:find("%d"), ch:find("%l"), ch:find("%s"), ch:find("%u"), ch:find("%w"), ch:find("%x"))
	emit(ch:find("%p"), ch:find("%c"), ch:find("%g"), ch:upper(), ch:lower(), ch:find("[%a%d]"), ch:find("[^%s]"))
end

-- What sim states refuse or hide
try(function()
	local t = {}
	t[{}] = 1
end)
try(function()
	local t = {}
	t[print] = 1
end)
emit(tostring({}), tostring(print), string.format("%s", tostring({})))
emit(math.random == nil, string.pack == nil, collectgarbage == nil, os == nil, debug == nil)
local weak = setmetatable({}, { __mode = "k" })
weak[1] = {}
emit(weak[1] ~= nil)
try(function()
	return ("x"):rep(2 ^ 40)
end)
