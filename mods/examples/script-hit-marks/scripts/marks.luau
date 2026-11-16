--!strict
-- The marks' shape, required by both files so the editor types state the same in each.
local marks = {}

-- How many marks are kept; a new one takes the oldest one's place
marks.SIZE = 8

export type Mark = {
	x: number, -- where the fighter was hit, in the stage
	y: number,
	launched: boolean, -- whether the hit launched
}

function marks.defaults()
	return {
		marks = {} :: { Mark },
		count = 0, -- hits this match
	}
end

return marks
