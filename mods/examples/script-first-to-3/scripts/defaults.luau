-- What the mode keeps between rounds. Both files require it, so the editor knows its shape.
return {
	wins = {} :: { number }, -- one for each of the match's players
	winner = -1,
	done = false,
	picks = nil :: any, -- the match everyone chose: a tgg.Match
}
