-- Faults: over the 4 MB a sim state has
local state = tgg.state({})

tgg.on("tick", function()
	local t = {}
	for i = 1, 8 do
		t[i] = string.rep("x", 1000000) .. i
	end
end)
