---@meta
-- Editor definitions of what the tests' setUp registers (main.cpp). Not embedded (resources.lua lists main.lua only).

---@type uitest.MadeUpCameras
madeUpCameras = nil
---@type uitest.MadeUpMicrophones
madeUpMicrophones = nil
---@type uitest.RecordingTrouble
recordingTrouble = nil

---What the tests look at besides the app.
---@class RecordingFiles
recordingFiles = {}

---Why this system has no encoder; "": it has one.
---@return string
function recordingFiles:cannotRecord() end

---@param path string
---@return boolean
function recordingFiles:exists(path) end

---Seconds; 0: it isn't a whole one.
---@param path string
---@return number
function recordingFiles:lengthOfMp4(path) end
