--!strict
-- A menu entry and the screen it opens. view.luau runs on each shown frame, on this machine
-- only, so nothing here can change a match.
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local presses = 0

local screen = tgg.screen.add("my-mod", {
	frame = function()
		local pressed = tgg.input.menu()
		if bit32.btest(pressed, tgg.menu.ACCEPT) then
			presses += 1
			tgg.menu.sound(tgg.sound.ACCEPT)
		elseif bit32.btest(pressed, tgg.menu.BACK) then
			tgg.menu.sound(tgg.sound.BACK)
			tgg.screen.close()
		end
	end,
	draw = function()
		tgg.draw.text(320, 200, 24, WHITE, tgg.align.CENTER, `A pressed {presses} times`)
		tgg.draw.text(320, 260, 16, WHITE, tgg.align.CENTER, "B goes back")
	end,
})

tgg.menu.add("main/my-mod", {
	label = "My mod",
	description = "Opens My mod's screen.",
	after = "main/vs",
	screen = screen,
})
