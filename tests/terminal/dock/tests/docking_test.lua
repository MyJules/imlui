-- An app's own tests see its docking: ApplicationWindow { docking = true } turns it on for them too.
test("the app's windows are docked, and its keys reach them", function(t)
    t:frames(5)
    expect(t:screen()):contains "Main   Other"
    expect(t:screen()):contains "\u{251C}"
    t:press("Alt+LeftArrow", "Alt+LeftArrow", "Alt+RightArrow", "F6")
    t:frames(3)
    expect(t:screen()):contains "second"
end)
