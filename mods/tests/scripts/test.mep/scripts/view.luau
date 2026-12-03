--!strict
local tgg = require("@tgg")

tgg.handoff.on("reset", function(payload)
	if payload.deny == true then
		return false, "denied"
	end
	tgg.status.emit("reset_done", { ok = true })
	return true
end)

tgg.on.init(function()
	tgg.status.set("ready", { active = true })
end)
