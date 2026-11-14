--!strict
-- What the player sees: drawn on each shown frame, reading sim.luau's state.
local tgg = require("@tgg")

local state = tgg.state({ landings = { 0, 0, 0, 0 } })

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	for p = 1, 4 do
		local player = tgg.player.at(p - 1)
		if player ~= nil and player.kind ~= tgg.player.NONE and player.hud_x >= 0 then
			local landed = state.landings[p]
			tgg.draw.text(player.hud_x, player.hud_y - 100, 18, WHITE, tgg.align.CENTER, `landed {landed}`)
		end
	end
end)
