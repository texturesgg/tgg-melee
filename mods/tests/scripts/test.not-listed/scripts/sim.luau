-- Refused: tgg reached other than as tgg.<name> hides what the script uses,
-- so the port can't list it
local name = "random"
local t = tgg
tgg.on("tick", function()
	t[name](6)
end)
