--!nocheck
-- The Luau spike's small sim script, the size most gameplay scripts are: a
-- combo counter per fighter and, with ARG "write", a little more damage while
-- a combo runs. Its costs are the ones a typical script pays.

local WRITE = ARG == "write"

local state = tgg.state({ combo = { 0, 0, 0, 0 }, idle = { 0, 0, 0, 0 }, best = 0 })

tgg.on("fighter_input", function(f)
	local i = f + 1
	state.idle[i] += 1
	if state.idle[i] > 45 then
		state.combo[i] = 0
	end
end)

tgg.change("fighter_damage", function(f, dmg)
	local i = f + 1
	state.combo[i] += 1
	state.idle[i] = 0
	state.best = math.max(state.best, state.combo[i])
	if WRITE and state.combo[i] > 2 then
		dmg.amount = dmg.amount * 1.1
	end
end)
