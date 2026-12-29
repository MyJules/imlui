-- The camera host's window (main.cpp): the list of cameras, and with `on` a camera's picture for a few seconds. What
-- it finds and what the camera does is logged as `camera_host:` lines. With `photo <path>` it takes one, too, with
-- `record <path>` it records for those seconds; the path `gallery` is the user's own pictures or videos. On a phone it
-- stays open, with a button for each camera, one for a photo and two for a recording, with and without sound, and saves
-- to the phone's gallery; what it saved last is shown again from there.
local phone = ui.platform == "android"
local on = phone or args[1] == "on"
local seconds = tonumber(args[2]) or (on and 5 or 1)
ui.app { app = "camera_host" } -- the album in the gallery, and on a phone the folder for its files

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
local recordPath = args[4] == "record" and args[5] or nil
local microphone = args[6] == "sound" and (args[7] or "default") or nil
local recordSpare = recordPath and 20 or 0 -- seconds for the camera to start and the file to be finished
if on and not phone then setTimeout(quit, (seconds + recordSpare) * 1000) end

local photoPath = args[4] == "photo" and args[5] or nil
local looks = phone or args[4] == "look"
local photoAfter = 1500 -- ms after the first picture: a webcam's first ones are dark
local shared = state { photo = "", video = "" } -- shown: a picture's `source`, a video's address
local lastPhoto
local recordings = 0

--- Puts a photo or a recording in the user's gallery.
local toGallery = async(function(source, options)
    local saved, item = pcall(await, saveToGallery(source, options))
    if not saved then return log.info("camera_host: not in the gallery: %s", tostring(item)) end
    log.info("camera_host: in the gallery: %s, album '%s': %s", item.name, item.album, item.path)
    if type(source) == "userdata" then
        lastPhoto = source -- its `source` is good while it lives
        shared.photo = source.source
    else
        shared.video = item.path
    end
end)

--- Saves what `camera` shows to `path`, and next to it as the camera saw it.
local takePhoto = async(function(camera, path)
    local taken, problem = pcall(function()
        if path == "gallery" then
            local photo = await(camera:capture())
            return await(toGallery(photo))
        end
        local shown, seen = camera:capture(), camera:capture { mirrored = false }
        for name, photo in pairs { [path] = await(shown), [path:gsub("(%.%w+)$", "-unmirrored%1")] = await(seen) } do
            log.info("camera_host: photo %d x %d: %s", photo.width, photo.height, await(photo:save(name)))
        end
    end)
    if not taken then log.info("camera_host: no photo: %s", tostring(problem)) end
end)

--- Records what `camera` shows until it is told to stop.
local record = async(function(camera, path, sound)
    local recorded, problem = pcall(function()
        local inGallery = path == "gallery" -- through a file of the app's
        if inGallery then
            recordings = recordings + 1
            path = ("%s/recording%d.mp4"):format(ui.storage.folder(), recordings)
        end
        local r = await(camera:record(path, { microphone = sound }))
        log.info("camera_host: recorded %d x %d, %.2f seconds, %d bytes, %s: %s", r.width, r.height, r.duration, r.size,
            r.message ~= "" and r.ended .. " (" .. r.message .. ")" or r.ended, r.path)
        if inGallery then await(toGallery(r, { move = true })) end
    end)
    if not recorded then log.info("camera_host: no recording: %s", tostring(problem)) end
    if not phone then quit() end
end)

local camera = Camera {
    args[3] or "default",
    active = on,
    width = "fill",
    height = "fill",
    frameListener = looks and light.listener or nil,
    onStatusChanged = function(self, status)
        log.info("camera_host: %s, %d x %d, %g a second", status, self.videoWidth, self.videoHeight, self.videoFrameRate)
        if status == "running" and photoPath then
            local path = photoPath
            photoPath = nil -- one
            setTimeout(function() takePhoto(self, path) end, photoAfter)
        end
        if status == "running" and recordPath then
            local path = recordPath
            recordPath = nil -- one
            record(self, path, microphone)
            setTimeout(function() self:stopRecording() end, seconds * 1000)
        end
    end,
    onError = function(_, message) log.info("camera_host: %s", message) end,
}

if looks then
    setInterval(function()
        if light.picture == "" then return end
        log.info("camera_host: sees %s, brightness %.2f, brightest at %.2f, %.2f", light.picture, light.brightness,
            light.spot.x, light.spot.y)
    end, 1000)
end

--- A phone's button that starts a recording for the gallery, and ends it.
local function RecordButton(text, sound)
    return Button { text = function() return camera.recording and "Stop" or text end, onClicked = function()
        if camera.recording then return camera:stopRecording() end
        record(camera, "gallery", sound)
    end }
end

return ApplicationWindow {
    title = "imlui camera",
    width = 640,
    height = on and 520 or 480,
    Column {
        padding = 8,
        spacing = 8,
        Text { text = function()
            if not on then return describe() end
            local text = camera.recording and ("recording: %.1f s"):format(camera.recordedTime) or camera.status
            -- In the same line: one that came with the picture could push the camera out of sight, which turns it off.
            if light.picture == "" then return text end
            return ("%s, %s, light %.2f at %.2f, %.2f"):format(text, light.picture, light.brightness, light.spot.x,
                light.spot.y)
        end },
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
                takePhoto(camera, "gallery")
            end },
            RecordButton("Record"),
            RecordButton("With sound", "default"),
            Button { "Off", onClicked = function() camera.active = not camera.active end },
        } or nil,
        phone and Row {
            spacing = 8,
            Image { source = function() return shared.photo end, width = 160, height = 160, fillMode = "fit",
                    visible = function() return shared.photo ~= "" end },
            Video { source = function() return shared.video end, width = 160, height = 160, autoplay = true, muted = true,
                    visible = function() return shared.video ~= "" end,
                    onEnded = function(self) log.info("camera_host: played %s, %.2f seconds", shared.video, self.duration) end,
                    onError = function(_, message) log.info("camera_host: not played: %s", message) end },
        } or nil,
        on and camera or nil,
    },
}
