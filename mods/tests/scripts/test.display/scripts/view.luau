-- Its view: watches shown frames, keeps its own count
local shown = 0

tgg.on("hud_draw", function()
	shown += 1
end)
