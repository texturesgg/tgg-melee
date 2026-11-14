-- A display script: it keeps counts and changes nothing, so it's free
local state = tgg.state({ frames = 0, updates = {} })

tgg.on("tick", function()
	state.frames += 1
end)

tgg.on("fighter_update", function(fighter)
	local key = `f{fighter}`
	state.updates[key] = (state.updates[key] or 0) + 1
end)
