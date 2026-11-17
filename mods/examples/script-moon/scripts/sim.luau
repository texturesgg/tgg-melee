--!strict
-- Everyone falls half as fast and hits launch a quarter further
local tgg = require("@tgg")

local SLOWER = { tgg.attribute.GRAVITY, tgg.attribute.FALL_SPEED, tgg.attribute.FAST_FALL_SPEED }

-- Fighters whose attributes are set this match. A set attribute lasts the match, so halve
-- them only the first time a fighter appears, not again after each KO.
local state = tgg.state({ done = {} :: { [tgg.Fighter]: boolean } })

-- Before the match's fighters appear (match_start comes after)
tgg.on.match_setup(function()
	state.done = {}
end)

tgg.on.fighter_spawn(function(fighter)
	if state.done[fighter] then
		return
	end
	state.done[fighter] = true
	for _, attribute in SLOWER do
		fighter:set_attribute(attribute, fighter:attribute(attribute) / 2)
	end
end)

tgg.change.fighter_damage(function(fighter, dmg)
	dmg.knockback *= 1.25
end)
