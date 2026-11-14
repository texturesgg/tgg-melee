--!strict
-- A rule: every hit does half again as much damage. sim.luau runs on each logic frame, the same
-- on every machine, so a rule plays the same for everyone in a netplay match.
local tgg = require("@tgg")

tgg.change.fighter_damage(function(fighter, damage)
	damage.amount *= 1.5
end)
