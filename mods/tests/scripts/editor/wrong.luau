--!strict
-- Two mistakes the editor catches from tgg.luau: a field the event doesn't
-- pass, and a player where a fighter goes
local tgg = require("@tgg")

local function heal(fighter: tgg.Fighter)
	fighter:set_percent(0)
end

tgg.on.fighter_land(function(fighter, land)
	if land.press_agee < 7 then
		local player = tgg.player.at(0)
		if player ~= nil then
			heal(player)
		end
	end
end)
