--!strict
-- Warns twice on line 7: a game float compared with a decimal a float can't hold. With
-- tgg.f32, or a number a float holds, it doesn't.
local tgg = require("@tgg")

tgg.on.fighter_update(function(fighter)
	if fighter.x < 0.8 or tgg.stage.camera_left() <= -0.1 then
		return
	end
	if fighter.x < tgg.f32(0.8) or fighter.y > -0.5 or fighter.y == 2 or fighter.action < 0.1 then
		return
	end
end)
