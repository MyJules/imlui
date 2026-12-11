-- "compactType": a Material design that only overrides the type ramp, as a dense tools design does. The skin test kit
-- checks it (tests/CMakeLists.txt: imlui_skin_tests' DESIGNS): its TokenDefaults check caught that an explicit token
-- table changed what the design's own type sizes drew.
registerDesign("compactType", {
    base = "material",
    label = "Compact type",
    type = {
        bodyLarge = { size = 14, lineHeight = 20 },
        bodyMedium = { size = 13, lineHeight = 18 },
        labelLarge = { size = 13, lineHeight = 18 },
        titleLarge = { size = 18, lineHeight = 24 },
        titleMedium = { size = 15, lineHeight = 20 },
    },
})
