--!strict
-- One-stock matches from a screen: pick fighters and a stage once, then play
-- one-stock, two-minute matches with no items until you go back.
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local picked: tgg.Match? = nil
local played = 0
local problem = ""

local function play()
	local match = picked
	if match == nil then
		return
	end
	match.stocks, match.time, match.items = 1, 120, -1
	local ok, why = tgg.play_match(match)
	problem = if ok then "" else `Can't start it: {why}`
end

local function choose()
	tgg.screen.choose_match(nil, function(match)
		if match == nil then
			tgg.screen.close() -- backed out of the character select
			return
		end
		picked = match
		play()
	end)
end

local screen = tgg.screen.add("one-stock", {
	enter = function(from_match)
		if from_match then
			played += 1
		else
			picked, played = nil, 0
			choose()
		end
	end,
	frame = function()
		local pressed = tgg.input.menu()
		if bit32.btest(pressed, tgg.menu.ACCEPT) then
			tgg.menu.sound(tgg.sound.ACCEPT)
			play()
		elseif bit32.btest(pressed, tgg.menu.Y) then
			choose()
		elseif bit32.btest(pressed, tgg.menu.BACK) then
			tgg.menu.sound(tgg.sound.BACK)
			tgg.screen.close()
		end
	end,
	draw = function()
		tgg.draw.text(320, 160, 30, WHITE, tgg.align.CENTER, `{played} played`)
		tgg.draw.text(320, 230, 18, WHITE, tgg.align.CENTER, "A plays again, Y picks again, B goes back")
		if problem ~= "" then
			tgg.draw.text(320, 290, 16, WHITE, tgg.align.CENTER, problem)
		end
	end,
})

tgg.menu.add("main/one-stock", {
	label = "One stock",
	description = "One-stock matches, again and again.",
	after = "main/vs",
	screen = screen,
})
