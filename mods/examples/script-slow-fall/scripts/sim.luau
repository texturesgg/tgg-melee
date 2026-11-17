--!strict
-- Game & Watch falls at half speed in the special fall that follows his up special.
local tgg = require("@tgg")

local GAME_AND_WATCH = "melee/game-and-watch"
-- His own action states, in his order from FIGHTER_FIRST: the up special on the ground and in the air
local UP_SPECIAL = tgg.action.FIGHTER_FIRST + 32
local UP_SPECIAL_AIR = tgg.action.FIGHTER_FIRST + 33

local function special_fall(action: number): boolean
	return action == tgg.action.FALL_SPECIAL
		or action == tgg.action.FALL_SPECIAL_F
		or action == tgg.action.FALL_SPECIAL_B
end

local state = tgg.state({
	-- Each fighter's own top fall speed, read the first time they appear this match. Read it
	-- only once: after a KO, the number this mod set could still be there.
	base = {} :: { [tgg.Fighter]: number },
	-- Fighters whose special fall started with the up special (an air dodge's doesn't count)
	from_up_special = {} :: { [tgg.Fighter]: boolean },
})

-- Before the match's fighters appear (match_start comes after)
tgg.on.match_setup(function()
	state.base = {}
	state.from_up_special = {}
end)

tgg.on.fighter_spawn(function(fighter)
	if state.base[fighter] == nil then
		state.base[fighter] = fighter:attribute(tgg.attribute.FALL_SPEED)
	end
end)

-- After each fighter's update, every frame: the speed for the state he's in now, used when he
-- next moves
tgg.on.fighter_update(function(fighter)
	local base = state.base[fighter]
	if fighter.behaves_as ~= GAME_AND_WATCH or base == nil then
		return
	end
	local action = fighter.action
	if action == UP_SPECIAL or action == UP_SPECIAL_AIR then
		state.from_up_special[fighter] = true
	elseif not special_fall(action) then
		state.from_up_special[fighter] = false
	end
	local slow = special_fall(action) and state.from_up_special[fighter] == true
	local speed = if slow then base / 2 else base
	if fighter:attribute(tgg.attribute.FALL_SPEED) ~= speed then
		fighter:set_attribute(tgg.attribute.FALL_SPEED, speed)
	end
end)
