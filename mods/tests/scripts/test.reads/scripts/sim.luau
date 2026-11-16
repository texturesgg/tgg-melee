--!strict
-- The curated layer's golden dump through the script API: each logic frame,
-- every fighter read for each fighter, in the order and form of the C dump
-- (TGG_REPLAY_READS_FULL), floats as %.9g. tools/replay-harness/script-reads.sh
-- compares the two.
local tgg = require("@tgg")

-- tgg/gen/reads.h's order: i a whole number, f a float, b a boolean, s text
local READS = {
	{ "character", "s" }, { "action", "i" }, { "action_frame", "f" }, { "x", "f" }, { "y", "f" },
	{ "facing", "f" }, { "grounded", "b" }, { "speed_x", "f" }, { "speed_y", "f" },
	{ "knockback_x", "f" }, { "knockback_y", "f" }, { "ground_speed", "f" }, { "percent", "f" },
	{ "stocks", "i" }, { "shield", "f" }, { "hitlag", "f" }, { "jumps_used", "i" },
	{ "jumps_max", "i" }, { "cancel_press_age", "i" }, { "intangible", "i" }, { "cpu", "b" },
	{ "out_of_play", "b" }, { "behaves_as", "s" }, { "controller", "i" }, { "stick_x", "f" },
	{ "stick_y", "f" }, { "stick_prev_x", "f" }, { "stick_prev_y", "f" }, { "cstick_x", "f" },
	{ "cstick_y", "f" }, { "buttons", "i" }, { "buttons_pressed", "i" }, { "trigger", "f" },
	{ "stick_x_age", "i" }, { "stick_y_age", "i" },
	{ "stick_x_age_kept", "i" }, { "stick_y_age_kept", "i" }, { "on_platform", "b" },
}

local function show(v: any, kind: string): string
	if kind == "s" then
		return if v == nil then "-" else v
	elseif kind == "b" then
		return if v then "1" else "0"
	elseif kind == "i" then
		return string.format("%d", v)
	end
	return string.format("%.9g", v)
end

tgg.on.tick_end(function()
	for n = 0, 7 do
		local fighter = tgg.fighter.at(n // 2, n % 2 == 1)
		if fighter ~= nil and fighter.character ~= nil then
			local line = { "reads", tostring(fighter.number) }
			for _, read in READS do
				table.insert(line, `{read[1]}={show((fighter :: any)[read[1]], read[2])}`)
			end
			tgg.log(table.concat(line, " "))
		end
	end
end)
