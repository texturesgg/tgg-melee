--!strict
-- Adds up the time spent in matches and keeps it in the mod's data folder, so it carries over
-- to the next time the game starts. view.luau runs on this machine only: its own variables
-- are plain locals, and only it can read and write files.
local tgg = require("@tgg")

local FILE = "seconds.txt"
local GREY = { r = 200, g = 200, b = 200 }

-- What earlier sessions added up, and this session's shown frames in matches
local saved = tonumber(tgg.data.read(FILE)) or 0
local frames = 0
local was_in_match = false

local function seconds(): number
	return saved + frames // 60
end

local function save()
	tgg.data.write(FILE, tostring(seconds()))
end

local function clock(total: number): string
	local hours, minutes = total // 3600, total // 60 % 60
	return if hours > 0 then `{hours}h {minutes}m` else `{minutes}m {total % 60}s`
end

tgg.on.frame(function()
	local in_match = tgg.in_match()
	if in_match and not tgg.control.paused() then
		frames += 1
	end
	-- Written once per match, when it ends, and when the game closes
	if was_in_match and not in_match then
		save()
	end
	was_in_match = in_match
end)

tgg.on.quit(save)

tgg.on.hud_draw(function()
	if tgg.settings.show and tgg.in_match() then
		tgg.draw.text(616, 24, 14, GREY, tgg.align.RIGHT, `played {clock(seconds())}`)
	end
end)
