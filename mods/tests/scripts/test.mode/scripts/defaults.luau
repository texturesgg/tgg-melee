-- The series' state, shared by both files so the editor types it
return {
	round = 0,
	wins = { 0, 0 },
	winner = -1,
	done = false,
	ticks = 0,
	updates = 0,
	picks = nil :: any,
	stages = "",
}
