--!strict
-- What the player sees: the log in the corner, read from sim.luau's state.
local tgg = require("@tgg")
local log = require("./log")

local state = tgg.state(log.defaults())

local WHITE = { r = 255, g = 255, b = 255 }
local GREY = { r = 170, g = 170, b = 170 }

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	local y = 40
	tgg.draw.text(24, y, 14, GREY, tgg.align.LEFT, `{state.total} hits`)
	-- Newest first
	for i = #state.hits, 1, -1 do
		y += 18
		tgg.draw.text(24, y, 14, WHITE, tgg.align.LEFT, log.line(state.hits[i]))
	end
end)
