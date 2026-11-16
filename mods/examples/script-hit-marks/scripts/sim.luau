--!strict
-- The simulation: it notes where each hit lands. A rollback puts state back as it was, so
-- a hit played again isn't noted twice.
local tgg = require("@tgg")
local marks = require("./marks")

local state = tgg.state(marks.defaults())

tgg.on.match_start(function()
	state.marks = {}
	state.count = 0
end)

tgg.on.fighter_damaged(function(fighter, damage)
	state.count += 1
	local slot = (state.count - 1) % marks.SIZE + 1
	state.marks[slot] = { x = fighter.x, y = fighter.y + 10, launched = damage.knockback > 0 }
end)
