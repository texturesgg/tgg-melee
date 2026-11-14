-- Faults: a loop that never ends runs out of its budget
local state = tgg.state({ n = 0 })

tgg.on("tick", function()
	while true do
		state.n += 1
	end
end)
