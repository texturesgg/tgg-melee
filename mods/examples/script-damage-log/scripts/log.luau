--!strict
-- The log's shape, required by both files: sim.luau keeps it in state and view.luau reads
-- state with the same defaults, so the editor types both the same.
local log = {}

-- How many hits the log keeps; the oldest drops off
log.SIZE = 5

export type Hit = {
	victim: number, -- the port that was hit, 0 to 3
	by: number, -- the port whose hit it was, or -1 for an item, the stage or a fall
	amount: number, -- the percent added
}

function log.defaults()
	return {
		hits = {} :: { Hit },
		total = 0, -- hits this match
	}
end

function log.line(hit: Hit): string
	local who = if hit.by >= 0 then `P{hit.by + 1}` else "something"
	return `{who} hit P{hit.victim + 1} for {string.format("%.1f", hit.amount)}%`
end

return log
