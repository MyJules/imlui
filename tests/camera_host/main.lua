-- The camera host's window (main.cpp): the list of cameras, and with `on` a camera's picture for a few seconds. What
-- it finds and what the camera does is logged as `camera_host:` lines. With `photo <path>` it takes one, too. On a phone
-- it stays open, with a button for each camera and one for a photo.
local phone = ui.platform == "android"
local on = phone or args[1] == "on"
local seconds = tonumber(args[2]) or (on and 5 or 1)
if phone then ui.app { app = "camera_host" } end -- its storage folder, for the photos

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

local photoPath = args[4] == "photo" and args[5] or nil
local photoAfter = 1500 -- ms after the first picture: a webcam's first ones are dark
local photos = 0

--- Saves what `camera` shows to `path`, and next to it as the camera saw it.
local takePhoto = async(function(camera, path)
    local taken, problem = pcall(function()
        local shown, seen = camera:capture(), camera:capture { mirrored = false }
        for name, photo in pairs { [path] = await(shown), [path:gsub("(%.%w+)$", "-unmirrored%1")] = await(seen) } do
            log.info("camera_host: photo %d x %d: %s", photo.width, photo.height, await(photo:save(name)))
        end
    end)
    if not taken then log.info("camera_host: no photo: %s", tostring(problem)) end
end)

local camera = Camera {
    args[3] or "default",
    active = on,
    width = "fill",
    height = "fill",
    onStatusChanged = function(self, status)
        log.info("camera_host: %s, %d x %d, %g a second", status, self.videoWidth, self.videoHeight, self.videoFrameRate)
        if status == "running" and photoPath then
            local path = photoPath
            photoPath = nil -- one
            setTimeout(function() takePhoto(self, path) end, photoAfter)
        end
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
        } or nil,
        phone and Row {
            spacing = 8,
            Button { "Photo", onClicked = function()
                photos = photos + 1
                takePhoto(camera, ("%s/photo%d.jpg"):format(ui.storage.folder(), photos))
            end },
            Button { "Off", onClicked = function() camera.active = not camera.active end },
        } or nil,
        on and camera or nil,
    },
}
