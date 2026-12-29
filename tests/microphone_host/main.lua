-- The microphone host's window (main.cpp): the list of microphones, and with `on` one's level for a few seconds. What it
-- finds and what the microphone does is logged as `microphone_host:` lines, the level twice a second. On a phone it stays
-- open, and a button turns it on.
local phone = ui.platform == "android"
local on = args[1] == "on"
local seconds = tonumber(args[2]) or (on and 5 or 1)

local function describe()
    local list, known = microphones()
    if not known then return "looking for microphones" end
    if #list == 0 then return "no microphones" end
    local lines = {}
    for _, m in ipairs(list) do lines[#lines + 1] = ("%s%s: %s"):format(m.name, m.default and " (default)" or "", m.id) end
    return table.concat(lines, "\n")
end

onMicrophonesChanged(function()
    log.info("microphone_host: %s", describe())
    if not on and not phone then setTimeout(quit, seconds * 1000) end
end)
if on and not phone then setTimeout(quit, seconds * 1000) end

local microphone = Microphone {
    args[3] or "default",
    active = on,
    onStatusChanged = function(self, status) log.info("microphone_host: %s %s", status, self.currentDevice) end,
    onError = function(_, message) log.info("microphone_host: %s", message) end,
}
setInterval(function()
    if microphone.status == "running" then log.info("microphone_host: level %.2f", microphone.level) end
end, 500)

return ApplicationWindow {
    title = "imlui microphone",
    width = 640,
    height = 320,
    Column {
        padding = 8,
        spacing = 8,
        microphone,
        Text { text = describe },
        Text { text = function() return "status: " .. microphone.status end },
        ProgressBar { value = function() return microphone.level end, width = "fill" },
        phone and Button { "On or off", onClicked = function() microphone.active = not microphone.active end } or nil,
    },
}
