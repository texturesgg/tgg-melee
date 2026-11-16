-- No shield: L, R and the analog triggers do nothing, so nobody shields, rolls, spot dodges
-- or air dodges. Z still grabs.
local tgg = require("@tgg")

tgg.change.fighter_input(function(fighter, input)
	input.buttons = bit32.band(input.buttons, bit32.bnot(tgg.button.L + tgg.button.R))
	input.trigger = 0
end)
