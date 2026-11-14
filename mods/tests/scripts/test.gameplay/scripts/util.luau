local util = {}

function util.key(frame: number, fighter: number): string
	return `{fighter}:{frame % 37}`
end

return util
