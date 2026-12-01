-- A theme a script sets applies, as in the app (the Engine applies a pending theme between frames): the design, the
-- colors, the fonts. Seen here by a button's height: 40dp under Material, Fluent's control height (32dp).
test("a theme the app sets applies", function(t)
    t:frames(1)
    expect(t:rect("increment").height):eq(40)
    theme { design = "fluent" }
    t:frames(2)
    expect(t:rect("increment").height):eq(32)
end)
