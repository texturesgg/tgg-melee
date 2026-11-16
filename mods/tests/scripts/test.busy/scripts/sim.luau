--!strict
-- Takes about 60% of a frame's budget each tick, so tgg-script run says it's over half
local tgg = require("@tgg")

local state = tgg.state({ n = 0 })

tgg.on.tick(function()
	for _ = 1, 3000 do
		state.n += 1
	end
end)
