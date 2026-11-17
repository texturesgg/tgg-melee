-- First to 3: everyone picks a character once, then one-stock rounds on random stages until
-- someone has three wins. The sim file decides and the view file draws. Everything here runs
-- the same on every game, so the mode plays online with no netplay code.
local tgg = require("@tgg")

local STAGES = { "melee/battlefield", "melee/final-destination", "melee/dream-land",
	"melee/yoshis-story", "melee/fountain-of-dreams", "melee/pokemon-stadium" }
local WIN = 3

local state = tgg.state(require("./defaults"))

local function next_round()
	local match = state.picks -- a plain table, so it lives in state
	match.stage = STAGES[tgg.session.random(#STAGES) + 1]
	match.stocks, match.time = 1, 180
	tgg.match.play(match)
end

tgg.screen.add("first-to-3", {
	title = "First to 3",
	enter = function(from_match)
		if not from_match then -- opened from the menu
			state.done = false
			tgg.match.choose({ stage = STAGES[1] }, function(match)
				if match == nil then
					return tgg.screen.close()
				end
				state.picks = match
				state.wins = table.create(#match.players, 0)
				next_round()
			end)
		elseif state.winner >= 0 then -- back from a round
			state.wins[state.winner + 1] += 1
			state.done = state.wins[state.winner + 1] >= WIN
		end
	end,
	frame = function() -- between rounds: anyone's A goes on
		for p = 0, tgg.session.players() - 1 do
			if bit32.btest(tgg.session.menu_input(p), tgg.menu.ACCEPT) then
				if state.done then
					tgg.screen.close()
				else
					next_round()
				end
				return
			end
		end
	end,
})

-- The last one standing takes the round
tgg.on.match_end(function()
	state.winner = -1
	if state.picks == nil then
		return
	end
	for p = 0, #state.picks.players - 1 do
		local f = tgg.fighter.at(p, false)
		if f and f.stocks > 0 then
			state.winner = p
		end
	end
end)
