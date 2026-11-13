--!nocheck
-- tgg.ucf's stick math (texturesgg/mods ucf/src/mod.c) in Luau, as a script
-- would write it: the game's floats are 32-bit, Luau's numbers 64-bit, so the
-- constants are the 32-bit ones (tgg.f32) and each float result is rounded
-- the way the game holds it. `tgg-melee --luau-ucf` checks it against the C
-- on every stick value.

local f32 = tgg.f32
local K_0001 = f32(0.0001)
local K_609 = f32(0.609375)
local K_59 = f32(0.59)
local K_8 = f32(0.8)

-- C's (int) cast: toward zero
local function trunc(v)
	if v < 0 then
		return math.ceil(v)
	end
	return math.floor(v)
end

-- (int) fmaf(fabsf(v), 80, -0.0001f) + 2: |v| * 80 is exact in a double
-- (24 + 7 bits), and so is subtracting the 32-bit 0.0001, so one rounding to
-- 32 bits is the fused result
local function rim_squared(x, y)
	local rx = trunc(f32(math.abs(x) * 80 - K_0001)) + 2
	local ry = trunc(f32(math.abs(y) * 80 - K_0001)) + 2
	return rx * rx + ry * ry
end

local function snap_cardinal(raw_x, raw_y, x, y)
	local snap = 6
	if (raw_x <= -80 or raw_x >= 80) and raw_y >= -snap and raw_y <= snap then
		return if raw_x < 0 then -1 else 1, 0
	elseif (raw_y <= -80 or raw_y >= 80) and raw_x >= -snap and raw_x <= snap then
		return 0, if raw_y < 0 then -1 else 1
	end
	return x, y
end

local function flick(now, before)
	local d = now - before
	return d * d
end

-- fmaf(x, x, f32(y * y)): x * x is exact in a double (48 bits); the sum
-- rounds to a double and then to 32 bits, two roundings where the C has one
local function sdi_squared(x, y)
	local yy = f32(y * y)
	return f32(x * x + yy)
end

local function compares(x, y, sdi_min, tumble_x)
	local sq = sdi_squared(x, y)
	local mask = 0
	if y <= -K_609 then
		mask += 1
	end
	if y > -K_59 then
		mask += 2
	end
	if y <= -K_8 then
		mask += 4
	end
	if f32(sdi_min * sdi_min) <= sq then
		mask += 8
	end
	if math.abs(x) < tumble_x then
		mask += 16
	end
	if x >= sdi_min then
		mask += 32
	end
	if rim_squared(x, y) > 80 * 80 then
		mask += 64
	end
	return mask
end

return {
	rim_squared = rim_squared,
	snap_cardinal = snap_cardinal,
	flick = flick,
	sdi_squared = sdi_squared,
	compares = compares,
}
