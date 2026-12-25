-- Sounds in a test: nobody hears them (the runner's native.audioFollowClock()), and the test's clock plays them. In
-- watch mode too. media/silence.wav: half a second.
local SOUND = "test:/media/silence.wav"

test("a sound plays on the test's clock, on no device", function(t)
    local ended = 0
    local sound = assert(playSound(SOUND, { onEnded = function() ended = ended + 1 end }))
    expect(#audio.outputs()):eq(0)
    expect(sound.playing):eq(true)
    expect(sound.position):eq(0)
    local from = time()
    t:wait(200)
    -- As far as the clock, less what it moved since the frame's start (a real clock in watch mode).
    expect(sound.position > 0.15 and sound.position <= time() - from + 0.001):eq(true)
    expect(ended):eq(0)
    t:waitUntil(function() return ended == 1 end)
    expect(sound.playing):eq(false)
    expect(time() - from > 0.49):eq(true)
    audio.volume = 0.25
end)

test("the volume a test set isn't the next one's", function()
    expect(audio.volume):eq(1)
end)

test("a paused sound waits", function(t)
    local sound = assert(playSound(SOUND))
    t:frames(3)
    sound:pause()
    t:frames(2)
    local at = sound.position
    t:wait(1000)
    expect(sound.position):eq(at)
    expect(sound.paused):eq(true)
end)

test("a test may mix by itself", function(t)
    native.audioOffline(true)
    local sound = assert(playSound(SOUND))
    t:wait(1000)
    expect(sound.position):eq(0)
    expect(native.audioRenderOffline(4800)):eq(0) -- how loud the 0.1 s were
    expect(math.abs(sound.position - 0.1) < 0.001):eq(true)
end)
