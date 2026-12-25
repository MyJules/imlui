---@meta imlui_feature_audio
-- The audio feature's editor definitions (imlui_add_app's FEATURES audio): written next to imlui.lua as
-- feature_audio.lua by the Lua definitions step when the program links the feature. Shipped with the feature's files
-- as imlui:/definitions/features/audio.lua. The AudioPlayer element's own fields and props are in types.lua, generated
-- from the program's registered types (AudioPlayer among them when the feature is linked).

---How `playSound` plays a sound.
---@class PlaySoundOptions
---@field volume? number Its gain, 0 and up (1, the file's own level, by default).
---@field pan? number -1 (left) to 1 (right); 0 by default.
---@field loop? boolean Starts again at the end, until stopped.
---@field paused? boolean Starts paused (`resume()` plays it).
---@field fadeIn? number Seconds from silence to `volume`.
---@field stream? boolean Decode as it plays (a long sound) rather than once at load; by default sounds longer than 20 seconds stream.
---@field onEnded? fun(sound: Sound) Called on the main thread, at the next frame, when it ends or is stopped.

---One playing of a sound (`playSound`'s). Its fields are read live; after it ended `playing` is false.
---@class Sound
---@field playing boolean Until it ended or was stopped (paused counts as playing).
---@field paused boolean
---@field position number Seconds from the start.
---@field duration number? Seconds, when the file tells.
---@field volume number Its gain now (during a fade, partway); setting it changes it at once.
---@field pan number -1 (left) to 1 (right).
---@field loop boolean
---@field onEnded fun(sound: Sound)?
local Sound = {}
---Stops it, at once or after a fade-out of `seconds`.
---@param seconds? number
function Sound:stop(seconds) end
function Sound:pause() end
function Sound:resume() end
---Goes from its volume to `volume` in `seconds` (0: at once).
---@param volume number
---@param seconds? number
function Sound:fade(volume, seconds) end
---Goes to `seconds` from the start.
---@param seconds number
function Sound:seek(seconds) end

---Plays the sound file `name` (WAV, Ogg Vorbis, MP3 or FLAC). A resource (relative to this script, or full) is loaded on
---first use and kept; a file by its full path (`"C:/music/a.ogg"`) is loaded each time, unless preloaded. nil when there is no output device (logged once). Raises for a bad argument or a file that isn't
---a sound.
---
---Needs `FEATURES audio` (docs/features.md).
---@param name string
---@param options? PlaySoundOptions
---@return Sound?
function playSound(name, options) end

---Loads the sound `name` now and keeps it, so its first `playSound` doesn't wait for the decoding.
---
---Needs `FEATURES audio` (docs/features.md).
---@param name string
---@param options? { stream: boolean? }
function preloadSound(name, options) end

---Calls `fn()` when output devices are plugged in or removed (when the chosen output went, the default took over).
---Scoped like onFrame. Returns a function that removes it.
---
---Needs `FEATURES audio` (docs/features.md).
---@param fn fun()
---@return fun() stop
function onAudioDevicesChanged(fn) end

---An output device.
---@class AudioOutput
---@field id integer
---@field name string
---@field default boolean Whether it is the system's default output.

---The master volume and the output device.
---
---Needs `FEATURES audio` (docs/features.md).
---@class imlui.audio
---@field volume number The gain of everything played, 0 and up (1 by default).
---@field output AudioOutput|integer|string|nil The output chosen (nil: the system's default). Set it to one of `outputs()`, its id or its name, or nil.
audio = {}
---The output devices there are now.
---@return AudioOutput[]
function audio.outputs() end

ui.playSound = playSound
ui.preloadSound = preloadSound
ui.onAudioDevicesChanged = onAudioDevicesChanged
ui.audio = audio

---@class imlui.native
---@field audioLoad fun(bytes: string, name: string, stream: boolean?): integer?, string? A sound from a file's bytes; nil and the message when it isn't one.
---@field audioIsPath fun(name: string): boolean Whether it is a file's full path, not a resource's name.
---@field audioLoadFile fun(path: string, stream: boolean?): integer?, string? A sound from a file's full path; nil and the message when it can't be read or isn't one.
---@field audioSoundInfo fun(sound: integer): number?, boolean Its duration in seconds (nil: unknown) and whether it streams.
---@field audioRelease fun(sound: integer) Forgets a sound; voices playing it go on.
---@field audioPlay fun(sound: integer, volume: number?, pan: number?, loop: boolean?, paused: boolean?, fadeIn: number?): integer?, string? A voice playing it; nil and the message when it can't ("no audio output device").
---@field audioVoice fun(voice: integer, op: "stop"|"pause"|"resume"|"fade"|"pan"|"loop"|"seek", a: any?, b: number?) Changes a voice.
---@field audioVoiceInfo fun(voice: integer): boolean?, boolean, number, number?, number Playing, paused, position, duration, volume; nothing once its end was taken.
---@field audioTakeEnded fun(): integer[]? The voices that ended since the last call. Internal: the feature's tick hook takes them.
---@field audioMasterGain fun(gain: number?): number Sets (with an argument) and returns the master gain.
---@field audioOutputs fun(): AudioOutput[]
---@field audioOutput fun(): AudioOutput? The chosen output, nil for the system's default.
---@field audioSetOutput fun(id: integer?): boolean?, string?
---@field audioDevicesChanged fun(): boolean Whether output devices came or went since the last call. Internal.
---@field audioWatchDevices fun(on: boolean) Reads the device list every two seconds while on. Internal.
---@field audioPlayerLoader fun(load: fun(base: string, name: string, stream: boolean?): integer?, (string|boolean)?) The loader AudioPlayer loads its source with. Internal: the feature's Lua part sets it.
---@field audioNullBackend fun(on: boolean) Tests: miniaudio's null backend (a device that consumes in real time, silent).
---@field audioFollowClock fun() Tests: no output device; the app's clock moves the sounds. A UI test starts so.
---@field audioOffline fun(on: boolean) Tests: no output device; audioRenderOffline mixes instead.
---@field audioRenderOffline fun(frames: integer): number, number Tests: mixes `frames` frames (48 kHz) offline; the peaks of the left and right channels.
