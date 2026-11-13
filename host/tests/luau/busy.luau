--!nocheck
-- The Luau spike's busy stateful sim script: it reads every fighter every
-- frame, keeps a lot of changing state of every kind (lists, sparse number
-- keys, string keys made and dropped, nested tables, fractional numbers), runs
-- the math library and table iteration over it, and with ARG "write" changes
-- the game (damage and stick input) from what it computed. Its per-frame
-- sums must be the same on every platform, and synctest and the rollback
-- test must find nothing.

local WRITE = ARG == "write"

local state = tgg.state({
	frame = 0,
	ring = {},
	ri = 0,
	words = {},
	acc = 0,
	damage = 0,
	fighters = {},
	log = {},
})

local function fighter_state(f)
	local key = f + 1
	local s = state.fighters[key]
	if s == nil then
		s = { actions = {}, path = 0, last_x = 0, last_y = 0, air = 0, ground = 0, peak = 0, inputs = 0, history = {} }
		state.fighters[key] = s
	end
	return s
end

tgg.on("tick", function()
	state.frame += 1
	local frame = state.frame
	state.ri = state.ri % 64 + 1
	state.ring[state.ri] = math.sin(frame * 0.01) ^ 2 + math.log(frame + 1) + math.atan2(frame, 7) / 3
	-- string keys made and dropped
	local k = string.format("k%d", frame % 37)
	state.words[k] = (state.words[k] or 0) + 1
	if frame % 5 == 0 then
		state.words[string.format("k%d", (frame // 5) % 37)] = nil
	end
	-- iteration order feeds the result
	local h = 0
	for key, v in state.words do
		h = (h * 31 + #key * 7 + v) % 4294967296
	end
	state.acc = bit32.bxor(state.acc, h)
	-- a sorted list rebuilt every frame
	local list = {}
	for i, v in ipairs(state.ring) do
		list[i] = v
	end
	table.sort(list)
	state.median = list[(#list + 1) // 2]
	if frame % 60 == 0 then
		table.insert(state.log, string.format("%d:%.6f:%08x", frame, state.median, state.acc))
		if #state.log > 20 then
			table.remove(state.log, 1)
		end
	end
end)

tgg.on("fighter_input", function(f, input)
	local s = fighter_state(f)
	local fighter = tgg.fighter
	local action = fighter.action(f)
	local x, y = fighter.x(f), fighter.y(f)
	s.actions[action] = (s.actions[action] or 0) + 1
	s.path += math.sqrt((x - s.last_x) ^ 2 + (y - s.last_y) ^ 2)
	s.last_x, s.last_y = x, y
	if fighter.grounded(f) then
		s.ground += 1
	else
		s.air += 1
	end
	s.peak = math.max(s.peak, fighter.percent(f) + fighter.action_frame(f) / 100)
	s.inputs += input.stick_x * 3 + input.stick_y * 5 + math.cos(input.cstick_x)
	table.insert(s.history, math.floor(x * 16) / 16)
	if #s.history > 30 then
		table.remove(s.history, 1)
	end
end)

tgg.change("fighter_input", function(f, input)
	if not WRITE then
		return
	end
	-- a small, computed nudge to the stick, inside its range
	local s = fighter_state(f)
	local nudge = math.sin(state.frame * 0.37 + f) * 0.02
	if s.air % 7 == 3 then
		input.stick_x = math.clamp(input.stick_x + nudge, -1, 1)
	end
end)

tgg.change("fighter_damage", function(f, dmg)
	state.damage += dmg.amount
	if WRITE then
		dmg.amount = dmg.amount * 1.25 + math.exp(-state.frame / 1000)
	end
end)
