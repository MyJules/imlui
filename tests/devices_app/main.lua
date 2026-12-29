-- An app with a camera and a microphone (tests/devices_app/CMakeLists.txt).
local settings = state { torch = false }

return ApplicationWindow {
    title = "Devices",
    width = 480,
    height = 480,
    Camera { id = "camera", width = 320, height = 240, torch = function() return settings.torch end },
    Switch { "Light", id = "light", visible = function() return camera.hasTorch end,
             onCheckedChanged = function(_, on) settings.torch = on end },
    Microphone { id = "microphone" },
    Text { text = function() return camera.status .. ", " .. microphone.status end },
}
