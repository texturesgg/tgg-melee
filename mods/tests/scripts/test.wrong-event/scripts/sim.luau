-- Refused: a write straight in a handler it does nothing in. fighter:set_percent works in
-- tick, fighter_spawn, fighter_update and fighter_damaged, not in fighter_damage.
local tgg = require("@tgg")
tgg.change.fighter_damage(function(fighter, dmg)
	fighter:set_percent(0)
end)
