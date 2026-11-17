--!strict
-- Draws the stage's blast zones (red) and how far the camera goes (blue): over the match where
-- the camera shows them, and as a small map in the top right corner with a dot for each fighter.
local tgg = require("@tgg")

local BLAST_ZONES = { r = 255, g = 70, b = 60, a = 230 }
local CAMERA = { r = 80, g = 160, b = 255, a = 220 }
local BACKING = { r = 0, g = 0, b = 0, a = 140 }
-- The players' colors, red, blue, yellow and green, then again
local PORTS = {
	{ r = 240, g = 60, b = 60 },
	{ r = 60, g = 110, b = 250 },
	{ r = 250, g = 210, b = 40 },
	{ r = 60, g = 200, b = 80 },
}
local MAP_WIDTH = 140 -- the map's width on screen

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	local left, right = tgg.stage.blast_zone_left(), tgg.stage.blast_zone_right()
	local top, bottom = tgg.stage.blast_zone_top(), tgg.stage.blast_zone_bottom()

	-- In the stage itself
	tgg.draw.world_box(left, bottom, right, top, 3, BLAST_ZONES)
	tgg.draw.world_box(tgg.stage.camera_left(), tgg.stage.camera_bottom(), tgg.stage.camera_right(), tgg.stage.camera_top(), 2, CAMERA)

	-- The map: the blast zones fill it, stage units scaled down, up on the stage up on the map
	if right <= left or top <= bottom then
		return
	end
	local scale = MAP_WIDTH / (right - left)
	local bounds = tgg.draw.bounds()
	local map_x, map_y = bounds.x + bounds.w - MAP_WIDTH - 16, 16
	local function at(x: number, y: number): (number, number)
		return map_x + (x - left) * scale, map_y + (top - y) * scale
	end
	local height = (top - bottom) * scale
	tgg.draw.rect(map_x, map_y, MAP_WIDTH, height, BACKING)
	tgg.draw.rect_outline(map_x, map_y, MAP_WIDTH, height, 2, BLAST_ZONES)
	local cx0, cy0 = at(tgg.stage.camera_left(), tgg.stage.camera_top())
	local cx1, cy1 = at(tgg.stage.camera_right(), tgg.stage.camera_bottom())
	tgg.draw.rect_outline(cx0, cy0, cx1 - cx0, cy1 - cy0, 1, CAMERA)
	-- The stage's middle
	local ox, oy = at(0, 0)
	tgg.draw.line(ox - 4, oy, ox + 4, oy, 1, CAMERA)
	local match = tgg.match.current()
	for port = 0, (if match then #match.players else 0) - 1 do
		local fighter = tgg.fighter.at(port, false)
		if fighter and not fighter.out_of_play then
			local x, y = at(fighter.x, fighter.y)
			local color = PORTS[port % #PORTS + 1]
			tgg.draw.circle(x, y, 3.5, { r = color.r, g = color.g, b = color.b, a = 255 })
			tgg.draw.circle_outline(x, y, 3.5, 1, { r = 0, g = 0, b = 0, a = 200 })
		end
	end
end)
