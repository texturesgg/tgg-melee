-- The menu entry and what the screen shows. Online, the host's main menu has it, and picking it
-- opens it on every game.
local tgg = require("@tgg")
local state = tgg.state(require("./defaults"))
local WHITE = { r = 255, g = 255, b = 255 }
local GOLD = { r = 255, g = 200, b = 0 }

local screen = tgg.screen.add("first-to-3", {
	draw = function()
		tgg.draw.text(320, 60, 30, WHITE, tgg.align.CENTER, if state.done then "Winner!" else "First to 3")
		local players = if state.picks then state.picks.players else {}
		for p = 0, #players - 1 do
			local player = players[p + 1]
			if player and player.kind ~= tgg.player.NONE then
				local name = tgg.session.name(p) or ("P" .. p + 1)
				local color = if state.done and p == state.winner then GOLD else WHITE
				tgg.draw.text(200, 140 + p * 40, 24, color, tgg.align.LEFT, name .. "   " .. state.wins[p + 1])
			end
		end
		tgg.draw.text(320, 400, 20, WHITE, tgg.align.CENTER, if state.done then "A to finish" else "A for the next round")
	end,
})

tgg.menu.add("main/first-to-3", {
	label = "First to 3",
	description = "One-stock rounds until someone wins three.",
	after = "main/vs",
	screen = screen,
})
