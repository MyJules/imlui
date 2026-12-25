-- The files of the browser test's app (tests/web/CMakeLists.txt).
return {
    { prefix = "app", base = ".", include = { "**/*.lua", "*.png", "*.srt" } },
    { prefix = "app", base = "../../../features/video/data", mount = "clips", include = { "*.mp4", "*.ogg" } },
    { prefix = "app", base = "../../../features/audio/data", mount = "sounds", include = "tone.*" },
}
