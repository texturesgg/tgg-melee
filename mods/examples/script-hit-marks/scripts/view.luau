--!strict
-- What the player sees and hears: a mark and a ring where each hit landed, fading over half
-- a second, and a sound for it from the side of the screen it's on.
local tgg = require("@tgg")
local marks = require("./marks")

local state = tgg.state(marks.defaults())

local SHOWN = 30 -- frames a mark stays
local SOUND = 174 -- the menus' cursor sound, from the game's common bank

local seen = 0 -- hits this view has heard of
local left = table.create(marks.SIZE, 0) -- frames left on each mark, 0 when it's gone

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	if state.count < seen then
		-- a new match, or a rollback took hits back
		seen = state.count
	end
	while seen < state.count do
		seen += 1
		local slot = (seen - 1) % marks.SIZE + 1
		left[slot] = SHOWN
		local mark = state.marks[slot]
		local x, _, shown = tgg.draw.world_to_screen(mark.x, mark.y)
		if shown then
			tgg.sound.play(SOUND, 0.6, (x - 320) / 320)
		end
	end

	local image = tgg.image.asset("mark.png")
	if image == nil then
		return
	end
	for slot, frames in left do
		local mark = state.marks[slot]
		if frames > 0 and mark ~= nil then
			local x, y, shown = tgg.draw.world_to_screen(mark.x, mark.y)
			if shown then
				local size = if mark.launched then 40 else 24
				local fade = math.floor(255 * frames / SHOWN)
				local tint = if mark.launched
					then { r = 255, g = 120, b = 80, a = fade }
					else { r = 255, g = 255, b = 255, a = fade }
				tgg.draw.image(image, x - size / 2, y - size / 2, size, size, tint)
				-- A ring that grows as the mark fades
				tgg.draw.circle_outline(x, y, size / 2 + (SHOWN - frames), 2, tint)
			end
		end
		left[slot] = math.max(frames - 1, 0)
	end
end)
