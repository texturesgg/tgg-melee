--!strict
-- A rule with a setting: the sticks' left and right are swapped before the fighter acts on
-- them. The setting isn't "local", so it counts for netplay along with the script: both
-- players need the same one to play together.
local tgg = require("@tgg")

tgg.change.fighter_input(function(fighter, input)
	if tgg.settings.who == "Player 1" and fighter.port ~= 0 then
		return
	end
	input.stick_x = -input.stick_x
	input.cstick_x = -input.cstick_x
end)
