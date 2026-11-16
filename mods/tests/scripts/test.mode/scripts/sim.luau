-- The gate's test mode (c-vs-luau gap 6): a shared screen that has the players choose once,
-- then plays tgg.settings.rounds time matches on stages from the session's random numbers,
-- scoring each by the lower percent at the end, and logs every round and the final score.
local tgg = require("@tgg")

local STAGES = { "melee/battlefield", "melee/final-destination", "melee/dream-land",
	"melee/yoshis-story", "melee/fountain-of-dreams", "melee/pokemon-stadium" }

local state = tgg.state(require("./defaults"))

local function next_round()
	local match = state.picks
	local stage = STAGES[tgg.session.random(#STAGES) + 1]
	match.stage = stage
	match.stocks, match.time, match.pause = 0, tgg.settings.seconds, false
	state.stages ..= string.sub(stage, 7, 9) .. " "
	local ok, why = tgg.play_match(match)
	if not ok then
		tgg.log("play_match: " .. tostring(why))
	end
end

local function start_match(): tgg.Match
	local m = tgg.match.new()
	local kind = if tgg.settings.humans then tgg.player.HUMAN else tgg.player.CPU
	m.players[1] = { kind = kind, character = "melee/fox", costume = 0, team = 0, cpu_level = 9 }
	m.players[2] = { kind = kind, character = "melee/falco", costume = 0, team = 0, cpu_level = 9 }
	return m
end

tgg.screen.add("series", {
	title = "Test series",
	enter = function(from_match)
		if not from_match then
			state.round, state.wins, state.done, state.ticks, state.stages = 0, { 0, 0 }, false, 0, ""
			tgg.screen.choose_match({ start = start_match(), stage = STAGES[1] }, function(match)
				if match == nil then
					return tgg.screen.close()
				end
				state.picks = match
				next_round()
			end)
			return
		end
		state.round += 1
		if tgg.settings.plant == "Fault in shared code" and state.round == 2 then
			error("a planted fault in shared code")
		end
		if tgg.settings.plant == "Differ in shared code" and state.round == 2 then
			state.ticks += 1 -- one game's setting only: its state differs from the others'
		end
		if state.winner >= 0 then
			state.wins[state.winner + 1] += 1
		end
		tgg.log(`round {state.round}: winner {state.winner}, {state.wins[1]} to {state.wins[2]}`)
		if state.round >= tgg.settings.rounds then
			state.done = true
			tgg.log(`series done: {state.wins[1]} to {state.wins[2]}, stages {state.stages}ticks {state.ticks}`)
			tgg.screen.close()
		else
			next_round()
		end
	end,
	frame = function()
		state.ticks += 1
	end,
})

-- A shared call from a match, through a helper so tgg-script check can't see it and the
-- runtime's own check is what stops it
local function shared_roll()
	tgg.session.random(2)
end

tgg.on.match_start(function(match)
	if tgg.settings.plant == "Shared call in a match" then
		shared_roll()
	end
	state.winner = -1
end)

tgg.on.fighter_update(function(fighter)
	state.updates += 1
	if tgg.settings.plant == "Fault in a match" and state.updates == 300 then
		error("a planted fault in a match")
	end
	if tgg.settings.plant == "Differ in a match" and state.updates == 300 then
		state.winner = 7 -- one game's setting only: its state differs from the others'
	end
end)

tgg.on.match_end(function()
	local a, b = tgg.fighter.at(0, false), tgg.fighter.at(1, false)
	if a and b then
		state.winner = if a.percent < b.percent then 0 elseif b.percent < a.percent then 1 else -1
	end
end)
