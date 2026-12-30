-- Recordings that fail in an app's UI tests, with the system's own encoder. A system without one has a test of that
-- instead (ui_tests.watch_recordings is skipped there, as the C++ tests are).
local noEncoder = recordingFiles:cannotRecord()
local folder

local function plugIn(t)
    folder = ui.storage.folder()
    madeUpCameras:plug { id = "desk", formats = { { width = 640, height = 480, frameRate = 30 } } }
    madeUpMicrophones:plug { id = "headset" }
    t:waitUntil(function() return camera.status == "running" and microphone.status == "running" end, 10000)
end

local function recordSome(t)
    t:click("record")
    t:waitUntil(function() return camera.recordedTime > 1 end, 20000)
end

-- What the app shows once the recording is over.
local function outcome(t)
    t:waitUntil(function() return t:text("clip") ~= "" end, 20000)
    expect(camera.recording):eq(false)
    expect(recordingFiles:exists(folder .. "/clip.mp4.partial")):eq(false)
    return t:text("clip")
end

if noEncoder ~= "" then
    test("without an encoder a recording says what is missing", function(t)
        plugIn(t)
        print(noEncoder)
        for _, broken in ipairs { false, true } do
            recordingTrouble:setEncoderBroken(broken)
            recordingTrouble:setDiskFull(broken)
            t:click("record")
            expect(outcome(t)):eq("not saved: Camera:record: " .. noEncoder)
            expect(recordingFiles:exists(folder .. "/clip.mp4")):eq(false)
        end
    end)
else
    test("the encoder fails and the file is kept", function(t)
        plugIn(t)
        recordSome(t)
        recordingTrouble:setEncoderBroken(true)
        expect(outcome(t)):eq("failed the encoder failed")
        expect(recordingFiles:lengthOfMp4(folder .. "/clip.mp4") > 1):eq(true)
        expect(camera.status):eq("running")

        recordingTrouble:setEncoderBroken(false)
        recordSome(t)
        t:click("record")
        expect(outcome(t)):eq("stopped ")
    end)

    test("the disk gets full and the file is kept", function(t)
        plugIn(t)
        recordSome(t)
        recordingTrouble:setDiskFull(true)
        expect(outcome(t)):eq("failed the disk is full")
        expect(recordingFiles:lengthOfMp4(folder .. "/clip.mp4") > 1):eq(true)
    end)

    test("a recording that can't begin leaves no file", function(t)
        plugIn(t)
        recordingTrouble:setEncoderBroken(true)
        t:click("record")
        expect(outcome(t)):eq("not saved: Camera:record: the encoder failed")
        expect(recordingFiles:exists(folder .. "/clip.mp4")):eq(false)

        recordingTrouble:setEncoderBroken(false)
        recordingTrouble:setDiskFull(true)
        t:click("record")
        expect(outcome(t)):eq("not saved: Camera:record: the file can't be written: the disk is full")
        expect(recordingFiles:exists(folder .. "/clip.mp4")):eq(false)
    end)

    test("the next test's recordings go well", function(t)
        plugIn(t)
        recordSome(t)
        t:click("record")
        expect(outcome(t)):eq("stopped ")
    end)
end
