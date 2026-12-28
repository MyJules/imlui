-- imlui._features.audio: the audio feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES audio), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there). Its native functions are the feature's (src/imlui/features/audio/lua_functions.cppm).
--
-- Sounds are resources, named like ui.resource's (relative to the calling script, or full), loaded once per Lua state
-- and kept, or files by their full path, which are loaded for each use: a user's music isn't kept in memory, and a file
-- may change. playSound returns a handle to one playing of it. A bad argument or a file that isn't a sound raises at the
-- caller's line; no output device is not an error: playSound returns nil (the log says why, once).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.audio is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native
local newRecord, addRecord, dropRecord, removeFrom = dsl.newRecord, dsl.addRecord, dsl.dropRecord, dsl.removeFrom
local liveFns, callReporting, callerScript = dsl.liveFns, dsl.callReporting, dsl.callerScript

local resourceOk, resource = pcall(require, "imlui.resource")
if not resourceOk then resource = nil end

local sounds = {} -- "<full name>|<stream>" -> sound id, for this Lua state (the C++ side forgets them with it)
local live = {}   -- voice id -> handle, while it plays: a sound played and forgotten still gets its onEnded

local optionKeys = { volume = true, pan = true, loop = true, paused = true, fadeIn = true, stream = true,
                     onEnded = true }

-- The sound `name` (a full path, or a resource resolved against `script`): its id, its full name and whether it is kept
-- for the next use; one that isn't, a file's unless `keep`, is the caller's to release. Raises at `level`.
local function soundFor(name, stream, script, level, keep)
    if type(name) ~= "string" then
        error("a sound's resource name or full path expected, got " .. type(name), level + 1)
    end
    local isPath = native.audioIsPath(name)
    local full, err = name, nil
    if not isPath then
        if resource == nil then error("audio: no resource system (the library runs without an engine)", level + 1) end
        full, err = resource.resolve(script, name)
        if not full then error(err, level + 1) end
    end
    local key = full .. "|" .. tostring(stream)
    local id = sounds[key]
    if id then return id, full, true end
    if isPath then
        id, err = native.audioLoadFile(full, stream)
    else
        local bytes, readErr = resource.read(full)
        if not bytes then error(readErr, level + 1) end
        id, err = native.audioLoad(bytes, full, stream)
    end
    if not id then error(err, level + 1) end
    local kept = keep or not isPath
    if kept then sounds[key] = id end
    return id, full, kept
end

local function checkOptions(opts, fn)
    if opts == nil then return {} end
    if type(opts) ~= "table" then error(fn .. ": options must be a table, got " .. type(opts), 3) end
    for k in pairs(opts) do
        if not optionKeys[k] then
            error(("%s: unknown option '%s' (volume, pan, loop, paused, fadeIn, stream, onEnded)"):format(fn,
                tostring(k)), 3)
        end
    end
    if opts.stream ~= nil and type(opts.stream) ~= "boolean" then error(fn .. ": `stream` must be a boolean", 3) end
    if opts.onEnded ~= nil and type(opts.onEnded) ~= "function" then
        error(fn .. ": `onEnded` must be a function", 3)
    end
    return opts
end

-- A handle: methods, and fields read live from the voice (playing, paused, position, duration, volume) until it
-- ends; then playing is false and position its duration.
local methods = {}

function methods.stop(h, seconds)
    if seconds ~= nil and type(seconds) ~= "number" then error("stop: seconds must be a number", 2) end
    if not rawget(h, "__ended") then native.audioVoice(h.__voice, "stop", seconds) end
end
function methods.pause(h) if not rawget(h, "__ended") then native.audioVoice(h.__voice, "pause") end end
function methods.resume(h) if not rawget(h, "__ended") then native.audioVoice(h.__voice, "resume") end end
function methods.fade(h, to, seconds)
    if type(to) ~= "number" then error("fade: a volume expected", 2) end
    if seconds ~= nil and type(seconds) ~= "number" then error("fade: seconds must be a number", 2) end
    if not rawget(h, "__ended") then native.audioVoice(h.__voice, "fade", to, seconds or 0) end
end
function methods.seek(h, seconds)
    if type(seconds) ~= "number" then error("seek: seconds expected", 2) end
    if not rawget(h, "__ended") then native.audioVoice(h.__voice, "seek", seconds) end
end

local Handle = {}

function Handle.__index(h, k)
    local m = methods[k]
    if m then return m end
    if k == "loop" or k == "pan" then return rawget(h, "__" .. k) end
    if k == "duration" then return rawget(h, "__duration") end
    local playing, paused, position, duration, volume
    if not rawget(h, "__ended") then playing, paused, position, duration, volume = native.audioVoiceInfo(h.__voice) end
    if playing == nil then -- ended (or forgotten with its Lua state)
        playing, paused, position, volume = false, false, rawget(h, "__duration") or 0, 0
    end
    if k == "playing" then return playing end
    if k == "paused" then return paused end
    if k == "position" then return position end
    if k == "volume" then return volume end
    return nil
end

function Handle.__newindex(h, k, v)
    if k == "onEnded" then
        if v ~= nil and type(v) ~= "function" then error("onEnded must be a function", 2) end
        rawset(h, "__onEnded", v)
    elseif k == "volume" then
        if type(v) ~= "number" then error("volume must be a number", 2) end
        if not rawget(h, "__ended") then native.audioVoice(h.__voice, "fade", v, 0) end
    elseif k == "pan" then
        if type(v) ~= "number" then error("pan must be a number", 2) end
        if not rawget(h, "__ended") then native.audioVoice(h.__voice, "pan", v) end
        rawset(h, "__pan", v)
    elseif k == "loop" then
        if not rawget(h, "__ended") then native.audioVoice(h.__voice, "loop", v and true or false) end
        rawset(h, "__loop", v and true or false)
    else
        error(("a sound handle has no field '%s' (volume, pan, loop, onEnded)"):format(tostring(k)), 2)
    end
end

function Handle.__tostring(h) return ("Sound(%s)"):format(h.__name) end

--- playSound(name, { volume, pan, loop, paused, fadeIn, stream, onEnded }?) -> handle | nil: plays the sound file
--- `name` (WAV, Ogg Vorbis, MP3 or FLAC; a resource, or a full path). nil when there is no output device.
function ui.playSound(name, opts)
    opts = checkOptions(opts, "playSound")
    local sound, full, kept = soundFor(name, opts.stream, callerScript(name), 2)
    local duration = native.audioSoundInfo(sound)
    local ok, voice, err = pcall(native.audioPlay, sound, opts.volume, opts.pan, opts.loop, opts.paused, opts.fadeIn)
    if not kept then native.audioRelease(sound) end -- the voice goes on
    if not ok then error(voice, 0) end
    if not voice then
        if err == "no audio output device" then return nil end
        error("playSound: " .. err, 2)
    end
    local h = setmetatable({ __voice = voice, __name = full, __duration = duration, __loop = opts.loop and true or false,
                             __pan = opts.pan or 0, __onEnded = opts.onEnded }, Handle)
    live[voice] = h
    return h
end

--- preloadSound(name, { stream }?): loads the sound now, so its first playSound doesn't wait for the decoding. It is
--- kept, a file of a full path too.
function ui.preloadSound(name, opts)
    if opts ~= nil and type(opts) ~= "table" then error("preloadSound: options must be a table", 2) end
    local stream = opts and opts.stream
    if stream ~= nil and type(stream) ~= "boolean" then error("preloadSound: `stream` must be a boolean", 2) end
    soundFor(name, stream, callerScript(name), 2, true)
end

--- AudioPlayer { source = "music/track.ogg", ... }: a sound as an element (src/imlui/features/audio/player.cppm).
--- `source` is a resource name or a full path; a relative name resolves (in C++, when it changes, so bindings work too)
--- against the folder of the script that created the player, stored as `__base`, through the loader below.
local player = ui.element("AudioPlayer")
-- What the element writes back when it changes: these (and `status`) until then, so a script reads them at once.
local playerDefaults = { playing = false, position = 0, duration = 0, volume = 1, muted = false, playbackRate = 1 }
local function playerIn(props, script)
    if type(props) ~= "table" then props = { props } end
    props.__base = script
    for k, v in pairs(playerDefaults) do
        if rawget(props, k) == nil then rawset(props, k, v) end
    end
    local source = rawget(props, "source") or rawget(props, 1)
    rawset(props, "status", (source == nil or source == "") and "empty" or "loading")
    return (player(props)) -- (not tail calls: a dev build's check of the props looks for the caller's frame)
end
function ui.AudioPlayer(props) return (playerIn(props, callerScript(nil))) end
-- In a script loaded as a resource, bound to it (tail calls included: `return AudioPlayer { ... }` in a component).
dsl.scriptBound.AudioPlayer = function(script) return function(props) return (playerIn(props, script)) end end

-- What AudioPlayer loads its source with: the sound id and whether it is shared with playSound's (else the player
-- releases it), or nil and why.
native.audioPlayerLoader(function(base, name, stream)
    local ok, id, _, kept = pcall(soundFor, name, stream, base, -1)
    if ok then return id, kept end
    return nil, id
end)

-- ui.audio: the master volume, the output devices.
local audio = {}

--- audio.outputs() -> { { id, name, default }, ... }: the output devices there are now.
function audio.outputs() return native.audioOutputs() end

ui.audio = setmetatable(audio, {
    __index = function(_, k)
        if k == "volume" then return native.audioMasterGain() end
        if k == "output" then return native.audioOutput() end
        return nil
    end,
    __newindex = function(_, k, v)
        if k == "volume" then
            if type(v) ~= "number" then error("audio.volume must be a number, got " .. type(v), 2) end
            native.audioMasterGain(v)
        elseif k == "output" then
            local id = v
            if type(v) == "table" then id = v.id end
            if type(v) == "string" then
                id = nil
                for _, o in ipairs(native.audioOutputs()) do
                    if o.name == v then id = o.id break end
                end
                if id == nil then error(("audio.output: no output device named '%s'"):format(v), 2) end
            end
            if id ~= nil and math.type(id) ~= "integer" then
                error("audio.output: an output (from audio.outputs()), its id or name, or nil expected", 2)
            end
            local ok, err = native.audioSetOutput(id)
            if not ok then error("audio.output: " .. err, 2) end
        else
            error(("audio has no field '%s' (volume, output, outputs)"):format(tostring(k)), 2)
        end
    end,
})

local deviceCallbacks = {} -- records (see newRecord in the elements part)
dsl.callbackLists[#dsl.callbackLists + 1] = deviceCallbacks
-- The device list is read again every two seconds (natively) only while a handler is live.
local watching = false
local liveDeviceFns = {}

--- Calls fn() when output devices are plugged in or removed (audio.outputs() then lists the new ones; when the chosen
--- output went, the default took over). Scoped like onFrame. Returns a function that removes it.
function ui.onAudioDevicesChanged(fn)
    if type(fn) ~= "function" then error("onAudioDevicesChanged: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(deviceCallbacks, rec)
    if not watching then
        watching = true
        native.audioWatchDevices(true)
    end
    return function()
        dropRecord(rec)
        removeFrom(deviceCallbacks, rec)
    end
end

--- dsl.deviceList(name, devices, version) -> list, onChanged: a kind of the system's devices as the DSL gives them, the
--- microphones here and the cameras in the camera feature's part. `devices` is the native list, nil until it is known,
--- and the first call starts to look; `version` how often it changed. `name` is the second function's, for messages.
function dsl.deviceList(name, devices, version)
    local list, listVersion = nil, -1 -- the list of that version, made once
    local function all()
        local now = version()
        if list == nil or now ~= listVersion then
            list = devices()
            listVersion = version()
        end
        return list or {}, list ~= nil
    end

    local callbacks = {} -- records (see newRecord in the elements part)
    dsl.callbackLists[#dsl.callbackLists + 1] = callbacks
    local live = {}
    local toldVersion = nil -- the last version the handlers know; nil: there were none
    local function onChanged(fn)
        if type(fn) ~= "function" then error(name .. ": a function expected, got " .. type(fn), 2) end
        local rec = newRecord(fn)
        addRecord(callbacks, rec)
        if toldVersion == nil then toldVersion = version() end
        all() -- looks for them from now on
        return function()
            dropRecord(rec)
            removeFrom(callbacks, rec)
        end
    end
    -- Each frame: whether they changed.
    dsl.tickHooks[#dsl.tickHooks + 1] = function()
        if toldVersion == nil then return end
        local now = version()
        if now == toldVersion then return end
        toldVersion = now
        local n = liveFns(callbacks, live)
        local fns = table.move(live, 1, n, 1, {})
        for i = 1, n do
            callReporting(fns[i])
            live[i] = nil
        end
    end
    return all, onChanged
end

--- microphones(): the system's microphones, `{ id, name, default }` each, and whether they are known yet: the first call
--- starts to look for them, without turning one on, and gives an empty list. The same table until they change.
--- onMicrophonesChanged(fn): calls fn() once they are known, and whenever one is plugged in or out. Scoped like onFrame.
--- Returns a function that removes it.
ui.microphones, ui.onMicrophonesChanged =
    dsl.deviceList("onMicrophonesChanged", native.microphoneDevices, native.microphoneVersion)

--- Microphone { "default" }: a microphone that is on, and its level (src/imlui/features/audio/microphone.cppm).
local microphone = ui.element("Microphone")
-- What the element writes back when it changes: these until then, so a script reads them at once.
local microphoneDefaults = { status = "off", currentDevice = "", level = 0 }
function ui.Microphone(props)
    if type(props) ~= "table" then props = { props } end
    for k, v in pairs(microphoneDefaults) do rawset(props, k, v) end
    return (microphone(props)) -- (not a tail call: a dev build's check of the props looks for the caller's frame)
end

-- Each frame: the voices that ended (their handles' onEnded), and whether the devices changed.
dsl.tickHooks[#dsl.tickHooks + 1] = function()
    local ended = native.audioTakeEnded()
    if ended ~= nil then
        for i = 1, #ended do
            local h = live[ended[i]]
            if h then
                live[ended[i]] = nil
                rawset(h, "__ended", true)
                local fn = rawget(h, "__onEnded")
                if fn then callReporting(fn, h) end
            end
        end
    end
    local changed = native.audioDevicesChanged()
    if changed or watching then
        local n = liveFns(deviceCallbacks, liveDeviceFns)
        if watching and n == 0 then
            watching = false
            native.audioWatchDevices(false)
        end
        if changed then
            local fns = table.move(liveDeviceFns, 1, n, 1, {})
            for j = 1, n do callReporting(fns[j]) end
        end
        for j = 1, n do liveDeviceFns[j] = nil end
    end
end
