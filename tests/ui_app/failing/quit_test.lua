-- t:quit(): an error in an onQuit callback fails the test, before anything after it; a second call does too.
test("an onQuit callback raises", function(t)
    onQuit(function() error("the onQuit callback failed") end)
    t:quit()
    expect(counter.count):eq(42) -- not reached: the script error is what the test reports
end)

test("quits twice", function(t)
    t:quit()
    t:frames(1)
    t:quit()
end)
