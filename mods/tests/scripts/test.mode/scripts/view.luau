-- Opens the test series from the main menu once, and draws its score
local tgg = require("@tgg")
local state = tgg.state(require("./defaults"))
local WHITE = { r = 255, g = 255, b = 255 }

local series = tgg.screen.add("series", {
	draw = function()
		tgg.draw.text(320, 60, 30, WHITE, tgg.align.CENTER, "Test series")
		tgg.draw.text(320, 140, 24, WHITE, tgg.align.CENTER, `{state.wins[1]} to {state.wins[2]}`)
	end,
})

-- The host opens it, once every game is in the session; the others follow
local opened = false
tgg.on.frame(function()
	if not opened and tgg.session.me() == 0 and tgg.session.players() >= tgg.settings.players then
		opened = tgg.screen.open(series)
	end
end)
