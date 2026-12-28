-- The camera host's window (main.cpp): the list of cameras, and with `on` a camera's picture for a few seconds. What
-- it finds and what the camera does is logged as `camera_host:` lines. On a phone it stays open, with a button for each
-- camera.
local phone = ui.platform == "android"
local on = phone or args[1] == "on"
local seconds = tonumber(args[2]) or (on and 5 or 1)

local function describe()
    local list, known = cameras()
    if not known then return "looking for cameras" end
    if #list == 0 then return "no cameras" end
    local lines = {}
    for _, camera in ipairs(list) do
        lines[#lines + 1] = ("%s (%s): %s"):format(camera.name, camera.facing, camera.id)
        for _, f in ipairs(camera.formats) do
            lines[#lines + 1] = ("    %d x %d, %g a second"):format(f.width, f.height, f.frameRate)
        end
    end
    return table.concat(lines, "\n")
end

onCamerasChanged(function()
    log.info("camera_host: %s", describe())
    if not on then setTimeout(quit, seconds * 1000) end
end)
if on and not phone then setTimeout(quit, seconds * 1000) end

local camera = Camera {
    args[3] or "default",
    active = on,
    width = "fill",
    height = "fill",
    onStatusChanged = function(self, status)
        log.info("camera_host: %s, %d x %d, %g a second", status, self.videoWidth, self.videoHeight, self.videoFrameRate)
    end,
    onError = function(_, message) log.info("camera_host: %s", message) end,
}

return ApplicationWindow {
    title = "imlui camera",
    width = 640,
    height = on and 520 or 480,
    Column {
        padding = 8,
        spacing = 8,
        Text { text = function() return on and "status: " .. camera.status or describe() end },
        phone and Row {
            spacing = 8,
            Repeater {
                model = function() return (cameras()) end,
                delegate = function(c)
                    return Button { c.name, onClicked = function() camera.device = c.id end }
                end,
            },
            Button { "Off", onClicked = function() camera.active = not camera.active end },
        } or nil,
        on and camera or nil,
    },
}
