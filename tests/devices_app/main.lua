-- An app with a camera and a microphone, which records (tests/devices_app/CMakeLists.txt).
ui.app { app = "Devices" }

local settings = state { torch = false, clip = "" }

local function saved(video)
    settings.clip = ("%s %s"):format(video.ended, video.message)
end
local function notSaved(problem)
    settings.clip = "not saved: " .. tostring(problem)
end

return ApplicationWindow {
    title = "Devices",
    width = 480,
    height = 480,
    Camera { id = "camera", width = 320, height = 240, torch = function() return settings.torch end },
    Switch { "Light", id = "light", visible = function() return camera.hasTorch end,
             onCheckedChanged = function(_, on) settings.torch = on end },
    Microphone { id = "microphone" },
    Text { text = function() return camera.status .. ", " .. microphone.status end },
    Button { id = "record", text = function() return camera.recording and "Stop" or "Record" end,
             onClicked = function()
                 if camera.recording then return camera:stopRecording() end
                 settings.clip = ""
                 camera:record(ui.storage.folder() .. "/clip.mp4", { microphone = "default" }):next(saved, notSaved)
             end },
    Text { id = "clip", text = function() return settings.clip end },
}
