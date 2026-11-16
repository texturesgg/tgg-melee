--!strict
-- Each post comes once, in order: a value twice or out of order is an error.
local tgg = require("@tgg")

local last = 0

tgg.on.posted(function(value)
	if value.ticks ~= last + 10 then
		error(`got {value.ticks} after {last}`)
	end
	last = value.ticks
end)
