-- Refused: a top-level variable changed from a function, which rollback
-- wouldn't put back
local state = tgg.state({})
local count = 0

tgg.on("tick", function()
	count = count + 1
end)
