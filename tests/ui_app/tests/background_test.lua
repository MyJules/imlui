-- Waiting for background work: it takes real time, which the simulated clock doesn't hurry. A wait gives up only
-- when its time has passed on both clocks, so a slow machine doesn't fail a test whose work just took longer.
test("a wait outlasts background work that takes longer than its frames", function(t)
    backend:work(250) -- 250ms of real time on a worker thread
    -- 1000ms of the simulated clock is 60 frames, a few milliseconds headless: the work isn't done by then.
    t:waitUntil(function() return backend.value == 1 end, 1000, "the work")
    expect(backend.value):eq(1)
end)
