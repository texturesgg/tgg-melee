--!strict
-- What the player sees: drawn on each shown frame, reading sim.luau's state.
local tgg = require("@tgg")

local state = tgg.state({ landings = {} :: { number } })

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	for p, landed in state.landings do
		local player = tgg.player.at(p - 1)
		if player ~= nil and player.kind ~= tgg.player.NONE and player.hud_y >= 0 then
			tgg.draw.text(player.hud_x, player.hud_y - 100, 18, WHITE, tgg.align.CENTER, `landed {landed}`)
		end
	end
end)
