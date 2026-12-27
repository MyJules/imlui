-- imlui._features.video: the video feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES video), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.video is a part of the DSL, not a module: require \"imlui\"", 2)
end
local callerScript = dsl.callerScript

--- Video { source = "intro.mp4", ... }: a video as an element (src/imlui/features/video/video.cppm). A relative
--- `source` resolves (in C++, when it changes, so bindings work too) against the folder of the script that created it,
--- stored as `__base`. `__terminal`: no pictures are decoded for a terminal, known before the first frame.
local video = ui.element("Video")
-- What the element writes back when it changes: these (and `status`) until then, so a script reads them at once.
local defaults = { playing = false, position = 0, duration = 0, videoWidth = 0, videoHeight = 0, volume = 1,
                   muted = false, playbackRate = 1, decoder = "auto", fullscreen = false, showSubtitles = true,
                   subtitleText = "", audioTrack = "default", bufferedPosition = 0, decoding = "unknown" }
local function videoIn(props, script)
    if type(props) ~= "table" then props = { props } end
    props.__base = script
    props.__terminal = ui.inTerminal
    for k, v in pairs(defaults) do
        if rawget(props, k) == nil then rawset(props, k, v) end
    end
    rawset(props, "audioTracks", {})
    local source = rawget(props, "source") or rawget(props, 1)
    rawset(props, "status", (source == nil or source == "") and "empty" or "loading")
    return (video(props)) -- (not tail calls: a dev build's check of the props looks for the caller's frame)
end
function ui.Video(props) return (videoIn(props, callerScript(nil))) end
-- In a script loaded as a resource, bound to it (tail calls included: `return Video { ... }` in a component).
dsl.scriptBound.Video = function(script) return function(props) return (videoIn(props, script)) end end
