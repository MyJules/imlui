-- Made-up cameras and microphones in an app's UI tests.
test("a camera and a microphone are plugged in", function(t)
    madeUpCameras:plug { id = "back", facing = "back", hasTorch = true,
                         formats = { { width = 640, height = 480, frameRate = 30 } } }
    madeUpMicrophones:plug { id = "headset" }
    t:waitUntil(function() return camera.status == "running" and microphone.status == "running" end, 10000)
    expect(camera.videoWidth):eq(640)
    expect(madeUpMicrophones:isOn("headset")):eq(true)
    t:click("light")
    t:waitUntil(function() return madeUpCameras:controls("back").torch end)
end)

test("the next test starts without any", function(t)
    t:waitUntil(function() return camera.status == "missing" and microphone.status == "missing" end)
    expect(#cameras()):eq(0)
end)

test("the camera is unplugged", function(t)
    madeUpCameras:plug { id = "desk" }
    t:waitUntil(function() return camera.status == "running" end, 10000)
    madeUpCameras:unplug("desk")
    t:waitUntil(function() return camera.status == "missing" end, 10000)
end)
