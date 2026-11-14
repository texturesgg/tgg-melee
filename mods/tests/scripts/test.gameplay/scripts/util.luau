--!strict
local tgg = require("@tgg")

local util = {}

function util.key(frame: number, fighter: tgg.Fighter): string
	return `{fighter.number}:{frame % 37}`
end

return util
