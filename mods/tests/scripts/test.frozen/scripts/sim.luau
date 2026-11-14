-- Faults: a top-level table is frozen once the script loads
local state = tgg.state({})
local seen = {}

tgg.on("tick", function()
	seen.frames = (seen.frames or 0) + 1
end)
