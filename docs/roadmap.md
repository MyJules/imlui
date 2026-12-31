# Roadmap

Work that is still open, and the decisions worth keeping about it. This page is the one list of open work: the
change that finishes an item takes it off this page, and [changelog.md](changelog.md) records what landed.

## Memory reliability

Goal: an imlui app's memory levels off and comes back down, whatever it does and however long it runs. In place: the
[leak suite](development.md#the-leak-suite) with its long mode and the [randomized churn](development.md#randomized-churn),
the `clang-asan` presets, the [memory stats, the overlay and the leak warnings](development.md#memory-stats-the-overlay-and-leak-warnings),
the cache registry and the rule that every per-ID or per-element structure is owned or bounded
([CODE_STYLE.md](../CODE_STYLE.md#memory-owned-or-bounded)), the [exit-time leak report](development.md#the-exit-time-leak-report),
[`tools/check.ps1`](development.md#before-merging-toolscheckps1) on every merge (the [CI](development.md#continuous-integration)
job), and the [soak tests](development.md#soak-tests) of the example apps. Left:

- **Longer soak runs.** The first runs were 75 minutes per app and renderer and found no leak in imlui. Left: runs of
  4 hours and more, before a release.
- **A bigger churn generator.** It grows with the library: custom elements, list models, `Canvas` painting, storage.
- **Other drivers.** With OpenGL a driver keeps a pool of framebuffer memory per window size (measured on NVIDIA:
  imlui's smoke app 38 → 48 MB, an app with many images 53 → 75 MB under fast resizing, flat after; SDL_GPU gives it back), and
  private bytes creep by 2 to 5 MB an hour outside the heaps, which SDL_GPU's don't. *Decided*: `renderer = "auto"` is
  Direct3D 12 on Windows ([Architecture](architecture.md#renderers), with the start-up costs measured). Left: the
  same measurements on AMD and Intel drivers.

## Fluent 2 (cross-platform)

Design `"fluent"` follows Fluent 2's web flavour (Fluent UI React v9), the same on every OS
([The Fluent design](theming.md#the-fluent-design)); its four steps landed ([changelog](changelog.md)). Left for later,
each small:

- **Controls**: v9 swaps a subtle button's, a checked toggle's and an outline tag's Regular icon for the Filled one on
  hover (imlui bundles Regular icons only); the validation message's icon is the Regular `error_circle`, not v9's
  DiamondDismiss12Filled (the icon subset has Regular 16 / 20 / 24 only); v9's small size also sets caption1 text and
  Regular button labels, which the size tokens don't.
- **Containers**: the Toast's intent icons are Regular (v9's are Filled, and its error icon is DiamondDismiss, not in
  the subset: `dismiss_circle` stands in); card sizes (small, large) and v9's 12dp medium padding; `Section`'s 12dp
  panel indent; `ListItem` keeps WinUI's row look and v9's selectable List isn't drawn; the drawer's items take the
  stack's spacing (v9's 2dp gap is `spacing = 0`); a shadow is cut where its parent clips; a menu reserves the icon slot
  per row (an `icon` prop), not menu-wide as v9's hasIcons does.
- **Motion**: the toast's stack room (CollapseDelayed's size phase).
- **Text**: a text of more than 2000 bytes without wrapping keeps ImGui's line spacing.
- Screenshots against Fluent UI React's storybook, side by side.

## Audit fixes

A read-through of the whole library (2026-12-11) found no crash or memory-safety bug on a normal path. Its fixes are
the four "audit:" entries of the [changelog](changelog.md), after two earlier audits' ("audit fixes", "fix: second
audit"). Left:

- Canvas paths keep their commands outside Lua's heap (`PathData` in `src/imlui/lua/painter.cppm`, capped at 65 536
  commands), so the collector doesn't see them.
- Docking, `font_check`, `imlui.types`, the calendar feature and the text editor were read later (2026-12-24); the
  fixes are in the [changelog](changelog.md). Left of that reading, seen and not changed:
  - Text editor: `text::textLines` can still start a wrapped line at a combining mark after a blank, which the
    editor's layout no longer does.
  - Calendar: the neutral look's time list (a terminal's too) opens at the current time, its Clear row out of view.
  - Docking: the hidden empty nodes of windows closed for good stay in ImGui's tree until the next build; a window
    that empties its area by becoming undockable may send one docking beside it to the central area in that frame
    (untested).
  - Docking: a theme or design switch that changes the gap between areas shifts their ratios, which is told and
    saved as the user's change.

## Smaller binaries and optional features

Goal: an app pays only for what it uses. Done ([changelog](changelog.md)): element properties as data, SDL without
its dynamic API and with `SDL_LEAN_AND_MEAN`, a small logger of imlui's own in place of spdlog (-229.5 KB in every
program), a section per function in every target with safe identical-code folding (on Android and with lld on Linux
too), and the [optional features](features.md) (`FEATURES`), with their looks per skin and their
tests per feature and core-only. A program that names no feature is a third smaller than where the work started
([Binary size](architecture.md#binary-size)). The size budget weighs it, and each feature, on Windows, Linux, Android
and the web ([Size budget](development.md#size-budget)). Left:

- **Audio**: visualisation (the output devices, `playSound` and `AudioPlayer` are done: [audio](features.md#audio); a
  microphone too: [microphone](features.md#microphone)).
- **Decisions on what was measured but not applied** ([Binary size](architecture.md#binary-size)): `-Oz` for the web
  (the `.wasm` -22%, the download -149 KB; slower code by an amount not measured yet: a frame-time comparison would
  decide), lld for `clang-linux-ship` (-179 KB, once the LLVM archive's `ld.lld` runs where `libxml2.so.2` is gone),
  Closure for the web's glue (needs `imlui.lib.js` to say `window.matchMedia`), and not linking the SDL_GPU renderer
  on the web (20 KB of SDL, more of imlui's).
- **A size budget entry for CI's Linux runner** (SDL with X11, Wayland and KMSDRM): the Linux job runs the check with
  `-NoSize` until one is added from a run's log ([Continuous integration](development.md#continuous-integration)).

## Video and camera

Planned (2026-12-24), steps 1 to 12 built: four optional features, `video` (a [`Video`](elements.md#video) element that
plays files and URLs, on Windows, Linux, Android and the web), `camera` (a `Camera` element: preview, photos), on
top of the video feature, `microphone` (a [`Microphone`](elements.md#microphone) element, and the sound for a recording),
on top of `audio`, and `recording` (a `Camera`'s `record()`), on top of `camera`.
On a real phone (2026-12-30, Android): a camera app with all of the camera's steps ran and worked; which of the
steps' "not tried" points that covers (lenses under zoom, the light, the focus, a recording's sound) was not noted.
*Decided*:

- **The system's codecs, none bundled.** Media Foundation on Windows, MediaCodec on Android, the browser's on the
  web; on Linux FFmpeg or GStreamer when the system has one, loaded at run time, else the feature reports that video
  isn't supported. One Lua API over a backend per system, as notifications and permissions have. H.264 with AAC in MP4
  is the one combination the docs promise everywhere. A bundled FFmpeg was considered and not taken (megabytes in
  every app that uses video, the LGPL's duties for a statically linked app, H.264's patents the app author's concern,
  no build of it in CMake).
- **The camera is SDL's on Windows and Linux** (vendored; its camera sources compiled inside the camera feature, so
  other apps pay nothing) **and imlui's own code on Android and the web** from the start: SDL's keeps Android's
  session to itself, so zoom, flash and focus could not be added to it, and on the web it has one unnamed camera.
- **Platforms**: Windows, Android, Linux, the web.
- **`camera` needs `video`, and `video` needs `audio`**: a video's sound goes through imlui's mixer (the app's
  volume, mute and output apply, and it stays in step with the picture). An app that names none pays nothing.
- **Linux**: FFmpeg first, with its table of offsets per major version; GStreamer later as a fallback, if it is
  asked for.
- A recording on the web is the type the browser writes (WebM in Firefox), which the app is told.

Found out before the first step (2026-12-24, by reading and by small programs outside the repository; nothing
measured on a real phone):

- **Frames on screen.** ImGui's texture protocol, which every renderer here follows, carries a texture whose pixels
  change each frame (RGBA only), the rasterizer and so the headless tests included. SDL_GPU's uploader sent a
  1920x1080 frame as eight submissions with a wait between them; it now has one buffer for a large update.
  `requestFrameAfter` paces a video at its own rate. No decoded frame reaches SDL_GPU without a copy (its public API
  imports no texture); the web can draw the browser's video straight into the canvas.
- **Colours.** Decoders and cameras give YUV (NV12, I420, YUY2). SDL here is built without its YUV conversion
  (`SDL_LEAN_AND_MEAN`), which would cost every app 126 KB, and Media Foundation's own conversion is eight times
  slower than taking NV12: imlui converts itself, on the decoder's thread first, in a shader if a phone asks for it.
- **Windows**: `IMFSourceReader` on a thread of the video's own, NV12 and PCM pulled, the sound through imlui's
  mixer. Its frames are padded (1080 rows come as 1088, known after the first sample), one clip with B-frames had
  its first picture 67 ms late, sound and picture restart apart after a seek, and Media Foundation is loaded on
  demand (Windows N has none).
- **Android**: the NDK's `AMediaExtractor` and `AMediaCodec`, no Java; ran on the API 29 and 36 emulators. The
  buffer layout differs per device.
- **The web**: the browser's video element plays its own sound (imlui forwards the volume); frames through
  `requestVideoFrameCallback`; autoplay with sound needs a gesture; a recording is MP4 in Chrome and Safari, WebM in
  Firefox, so recording tells the app the type it wrote.
- **Linux**: FFmpeg loaded at run time works with no headers at build time, with a table of struct offsets per major
  version (58 to 63 today, a row a year; an unknown major is refused), GStreamer as a possible fallback (stable ABI,
  a slow first start). A default Ubuntu GNOME desktop has neither with H.264: the error names what to install.
- **Sound**: the audio feature needs one addition, playing a source the caller gives; `video` then depends on
  `audio`. The output's delay isn't known, so sound over Bluetooth lags the picture by 100 to 200 ms at first.
- **SDL's camera** (3.4.20): usable for the first step on Windows, Android and Linux's V4L2, not as built here (no
  YUV camera opens). Compiled inside the camera feature from SDL's own sources it costs camera apps about 20 KB and
  others nothing, taking native frames that imlui converts; that uses SDL's internal functions (rechecked at each
  SDL update). It gives no zoom, flash or focus and keeps Android's session to itself, so imlui's own Android code
  replaces it at that step; on the web imlui's own JavaScript is better from the start (SDL's has one unnamed camera
  and reads every frame back). A fake camera drives the real pipeline in tests.
- **Sizes**: on Windows the decoder is 28 KB, as estimated (25 to 45 KB a platform), the common part about 125 KB,
  more than the 60 to 90 KB estimated. On Android the decoder is 40 KB, the whole 152 KB over
  audio (arm64; 44 and 164 KB on x86_64). On the web it is 41 KB over audio, everything included. On Linux
  it is 172 KB over audio.
- **Tests**: a one-second H.264 and AAC clip is 6 KB; most tests need no codec (a fake decoder, audio's offline
  mode). In [CI](development.md#continuous-integration) the real decoder's tests run on Linux, with Ubuntu's FFmpeg;
  GitHub's Windows runner is a Windows Server and its image doesn't add the Media Foundation feature, so there they
  likely skip (not checked in a run's log).

The steps, each landing alone with tests that need no hardware (a generated clip, a fake camera):

1. **Moving pictures on screen**: done ([changelog](changelog.md)). A texture that takes a new frame each tick without
   going through Lua, on every renderer ([Images](architecture.md#images)), and the feature
   [`video`](features.md#video) with the frame type, the colour conversion, the queue and the presenter
   ([Architecture](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)), which the camera's
   preview uses too.
2. **`Video` on Windows**: done ([changelog](changelog.md),
   [Architecture](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)).
   Tried with files, resources and a local HTTP server, one that stalls and one that never answers included. Not
   tried: https and servers on the internet, videos of an hour, 4K on screen, HEVC, Windows N, sound over Bluetooth.
   Left:
   - **The 67 ms** by which Media Foundation gives a clip with B-frames its first picture late are gone, but for a URL
     whose index is behind its pictures, and a fragmented MP4.
   - **HDR in VP9 in an MP4** isn't known for HDR (in a WebM it is): Media Foundation doesn't tell.
3. **`Video` on Android**: done ([changelog](changelog.md),
   [Architecture](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)).
   Tried on the API 29 and 36 emulators (x86_64, the emulator's decoder and Android's software one) with files,
   resources, a local HTTP server that stalls, drops connections and never answers, and one https address. Not tried: a
   real phone and its hardware decoders, 4K, sound over Bluetooth, a call or another app taking the sound.
4. **`Video` on the web**: done ([changelog](changelog.md),
   [Architecture](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)): the browser's own
   video drawn into the canvas, behind an interface the element talks to (`Playback`), not a `Decoder`.
   Tried in Chrome 159 on Windows, headless ([browser tests](development.md#browser-tests)), a server that stalls and one
   that breaks off included. Not tried: Firefox, Safari, a phone's browser, HEVC, HDR, 4K. Left:
   - **Safari and iPhones**: they let a page start sound only inside the tap's own event, and the app hears of a tap in
     its next frame, so a play button may be refused there. An iPhone has no volume for a page to set, only muted.
   - **A video track the browser can't decode** next to a sound it can (HEVC with AAC) is likely its sound alone, 0 x 0
     pixels and no error: not tried.
5. **`Video` on Linux**: done ([changelog](changelog.md),
   [Architecture](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)), with the system's FFmpeg.
   Tried in WSL2 with FFmpeg 4.4, 5.1, 6.1, 7.1, 8.0, 8.1 and 9.1: files, resources, a local HTTP server that stalls,
   drops connections and never answers; MP4, MKV, WebM, MPEG-TS, HEVC, VP9 and AV1. Not tried: a real Linux desktop and its
   sound output, https to a real server, ARM, Fedora's `ffmpeg-free`. Left:
   - **A row in the table of offsets for each new major of FFmpeg**, about one a year (`tools/ffmpeg/offsets.c` prints
     it): until then an app refuses that version.
   - **Looking up a server's name** can't be cancelled: closing such a video doesn't wait, its thread ends when the
     system gives up.
   - **A long video from a server without ranges on Android**: the system may ask for a part of it on its own when it
     reads faster than the file comes (seen once on the emulator, reading 40 MB at ten times the speed), and the video
     ends as "the connection was lost" then. Not tried at the speed it plays at.
   - **A server that doesn't answer in ranges**: a seek is refused and a loop opens the video again; the loop wasn't
     tried with FFmpeg.
   - **GStreamer** as a fallback, if it is asked for.
6. **`Camera`, preview and devices**: done on Windows, Linux, Android and the web ([changelog](changelog.md),
   [Architecture](architecture.md#camera-feature-srcimluifeaturescamera-target-imluifeature_camera)), with SDL's drivers,
   on Android imlui's own code, and the browser's.
   Tried with made-up cameras, SDL's drivers with a made-up device among them, and with one real USB webcam on Windows
   (1024 x 768 at 30 a second, an uncompressed format: the colors and the proportions are right, and it goes off at the
   end). Not tried with a real one: which way it is mirrored, Motion JPEG, a camera another app has, unplugging one,
   Windows' privacy switch, V4L2 with a device at all. On Android tried on the API 29 and 36 emulators with their
   made-up cameras, front and back, the phone turned four ways, another app taking the camera, the camera service ending. Not tried: a real phone (how its
   planes lie, its colors, its rates in the dark), a camera plugged into one, a foldable, a camera the device's policy
   forbids. On the web tried in Chrome on Windows with its made-up cameras alone: not
   with a real one, in Firefox, or on a phone (front and back, a turned phone). Left:
   - **`permission("camera")` in a browser** always says `"granted"`: it could follow `navigator.permissions`.
   - **Foldables**: a camera whose sensor's orientation changes as the phone is folded (Android's
     `INFO_DEVICE_STATE_SENSOR_ORIENTATION_MAP`) keeps the turn it had when it was turned on.
   - **Formats that are skipped** on the desktop: UYVY, YVYU, NV21, and on Windows RGB. A camera with nothing else
     isn't listed.
7. **Photos**: done on Windows, Linux, Android and the web ([changelog](changelog.md)): [`Camera`](elements.md#camera)'s
   `capture()`, the stream's picture as a [`Picture`](elements.md#a-picture-taken). *Decided* 2026-12-28: a photo is as shown,
   so mirrored if the preview is, and `capture { mirrored = false }` is what the camera saw; it is as large as the
   stream. Its file says when it was taken (EXIF) and nothing of the camera, the app or the place; the date was read
   back by Windows (WIC, Explorer), by Android's gallery (API 29 and 36 emulators) and in Chrome's download. Not tried:
   a real phone, a browser's real camera, a Linux desktop's gallery with that date. Left:
   - **Photos in the camera's own size on Android, with its real flash** are done (2026-12-30): `photoResolution = "full"`. *Decided* 2026-12-30:
     a prop and not an option of `capture()`, as the camera has to be opened with it (an option would stop the preview, and end a recording, at the
     first photo); `"stream"` is the default, as `"full"` costs every app with a `Camera` memory and a second output, comes later and can fail when the camera goes off; in the stream's proportions; 25 megapixels at most. Tried with made-up cameras, on Android 10's emulator (1080 x 1920, no flash) and on Android 16's, whose
     cameras gave 1080 x 1920 and 1856 x 1044 of stills of 1920 x 1440 and 1856 x 1392, upright held upright and sideways, zoomed, during a
     recording, and said that their flash fired. Of the phone's own file only the pixels are kept, so a saved one says when it was taken and nothing else. Not tried: a real phone at all (whether its session takes both outputs, how large and how fast its photos are, how
     they look with the flash in the dark, what 12 megapixels do to its memory).
   - **A browser's own photo** (`ImageCapture.takePhoto`): not now. Chrome has it, and on a phone it takes the photo in a new session of the camera, so
     the preview and a recording stop for it; what it shows beside the stream (its proportions, a zoom, the turn) would have to be tried on phones. The prop is there for it.
   - **On Windows and Linux** a webcam's photo is its stream's: some have a still of their own, which SDL's drivers don't offer.
8. **Microphone capture**, a feature of its own (`microphone`, on `audio`): done on Windows, Linux, Android and the web
   ([changelog](changelog.md), [Architecture](architecture.md#microphone-feature-srcimluifeaturesmicrophone-target-imluifeature_microphone)): [`Microphone`](elements.md#microphone), `microphones()`, and timed samples
   in C++ for step 9. Tried with made-up microphones, miniaudio's null device and Chrome's. Not tried: a real
   microphone on any system, one that is busy or unplugged there, Bluetooth, Windows' privacy switch, PulseAudio and ALSA with
   a device, a real phone, Firefox, Safari. Left:
   - **`permission("microphone")` in a browser** always says `"granted"`, as the camera's.
   - **A phone that gives silence** because another app has the microphone: Android tells it
     (`AudioRecordingCallback`), imlui doesn't ask.
9. **Recording**, a feature of its own (`recording`, on `camera`): video with sound to MP4 through the system's encoders.
   Done on Windows and Android ([changelog](changelog.md),
   [Architecture](architecture.md#recording-feature-srcimluifeaturesrecording-target-imluifeature_recording)): [`Camera`](elements.md#camera)'s
   `record()`, and all of it that isn't a system's. Tried with made-up cameras and microphones, the GPU's encoder and the software one. Not
   tried: a real camera and microphone (whether sound and picture are together there), an hour, a full disk on Windows (it is tried on Linux and Android), an Intel, AMD or
   Qualcomm GPU, Windows N, a GPU's driver that really fails on the way: the tests break the system's encoders themselves
   ([how it ends then](architecture.md#recording-feature-srcimluifeaturesrecording-target-imluifeature_recording)). An encoder that hangs instead of failing holds the
   recording's end up until the app closes, without a file. Left:
   - **Linux** (done, the system's FFmpeg): tried in WSL2 alone, with NVIDIA's encoder, VA-API over Direct3D 12, x264 and
     OpenH264. Not tried: a Linux desktop, a real camera, an Intel or AMD driver's VA-API of its own (the low-power
     entry included), Fedora, openSUSE, ARM. `h264_v4l2m2m` (a Raspberry Pi's) isn't used: x264 is.
   - **Android on a phone**: tried on the emulators only (Android 10 and 16), whose encoders are in software. Not tried: a
     device's own encoder, its layouts and sizes, a real camera's and microphone's sync, 4 GB, an hour. A
     surface as the encoder's input would save a copy of each picture, not more: worth it only if a phone leaves pictures out.
   - **The web** is done ([Recording](architecture.md#recording-feature-srcimluifeaturesrecording-target-imluifeature_recording)) and tried in
     Chrome with its made-up devices. Not tried: a real camera and microphone, Firefox (a WebM there), a phone's browser, an hour.
   - **Pausing a recording**, if it is asked for.
10. **Saving to the gallery**: done ([changelog](changelog.md),
    [Architecture](architecture.md#gallery-feature-srcimluifeaturesgallery-target-imluifeature_gallery)), a feature of its own (`gallery`):
    [`saveToGallery()`](lua-api.md#saving-to-the-gallery). Tried in folders of the tests' own, on Android's emulators (API 29 and 36) and in Chrome.
    Not tried: a real phone's gallery app, an SD card, a real Linux desktop's gallery, Firefox. Left:
    - **A `content://` address** (Android's `pickSaveFile`) for `Picture:save` and `Camera:record`, neither of which takes
      one: a recording would be copied there once it is whole.
    - **HEIC, AVIF and WebP in an `Image`** (of [the user's files](elements.md#a-picture-of-the-users), which it takes now): some phones save
      photos as HEIC. No codec of imlui's own; the systems have one: Android's `ImageDecoder` (HEIC and WebP from
      API 28, AVIF from 31; by JNI, or the NDK's `AImageDecoder` from API 30), WIC on Windows (WebP; HEIC and AVIF only
      with the Store's extensions installed), a browser's `createImageBitmap`. Android's would also decode a JPEG at a fraction of
      its size, which saves the peak of a large photo. An optional feature, if it is asked for.
    - **A picked file's address after a restart** on Android: SDL's picker doesn't keep the permission
      (`takePersistableUriPermission`), so it ends with the run.
    - **A recording written straight into the gallery** on Android, without the copy (the NDK's muxer takes a descriptor):
      worth it only if the copy of a long one is a nuisance on a phone.
11. **Zoom, light and focus**: done ([changelog](changelog.md),
    [Architecture](architecture.md#camera-feature-srcimluifeaturescamera-target-imluifeature_camera)): [`Camera`](elements.md#camera)'s `zoom`, `torch`,
    `focusAt()` and `capture`'s `flash`. Tried with made-up cameras, in Chrome with one that says it can do all of it, and on
    Android's emulators: 16 has a camera with a zoom, a light and a focus of its own, 10 takes the zoom and doesn't show it. Not tried: a real phone at all
    (whether its lenses change with the zoom, how long its light and its focus take, when it says that it is dark), a phone's browser (whether Chrome on Android gives a page
    the zoom without asking for it first; the picture's middle takes over if not). Left:
    - **`exposure` and a tap that sets the brightness alone** (`canMeter`) are done (2026-12-30). *Proposed, for the user's review*: EV with the camera's own
      range, as `zoom` has its own, not -1 to 1; `focusAt()` does both for one tap and the two abilities say what, no `meterAt()`. Tried with made-up cameras,
      in Chrome with one that says it can, and on Android 16's emulator, whose front camera gets darker and brighter with it and takes the place for the light. Not tried: a real phone, a phone's browser.
    - **The light, the focus and the brightness on Windows and Linux**: SDL's camera drivers offer none of them, nor a webcam's own zoom. Both systems have them
      (Windows' `IAMCameraControl`, V4L2's controls); imlui would talk to them beside SDL.
12. **A camera's frames for an app's C++**: done ([changelog](changelog.md),
    [Extending](extending.md#reading-a-cameras-pictures-in-your-own-c)): a `FrameListener`. Tried with made-up cameras. Not
    tried: a real camera, a phone, a real decoder, Firefox. Not planned: a decoder in imlui, or pixels in Lua (too slow
    for this). Scanning as a feature (`onCode`, with the system's detector where there is one) could be built on it if it
    is asked for.

Whatever is built, real phones and real webcams stay unverified until one is tried: the emulator's camera and a
virtual webcam prove the code path, not the picture, a device's orientation or its hardware encoder.

A better `Video` (asked for 2026-12-25; Safari and iPhones are left out for now), in four rounds, each merged and
checked before the next:

1. **Formats** and **the API players expect**, side by side:
   - Done ([changelog](changelog.md)): 10-bit and HDR pictures shown (mapped to the screen's range) on Windows, Android
     and Linux; pixels that aren't square; the 67 ms of a clip with B-frames on Windows; `content://` addresses on
     Android.
   - The API players expect: done ([changelog](changelog.md)): `playbackRate`, `poster`, `fullscreen`, the transport's
     volume, the screen kept on. Not tried: a phone, a real Linux desktop's screen
     saver, full screen in a browser that isn't headless.
2. **Tracks, loading and text**:
   - Done ([changelog](changelog.md)): the choice of a sound track (`audioTracks`, `audioTrack`) and how much of a URL has
     loaded (`bufferedPosition`). Open: the transport doesn't show what has loaded, as a skin's slider has no second
     range (`Skin::slider` would need one, a change for every skin). Not tried: a phone, Safari and Firefox.
   - Subtitles from `.srt` and `.vtt` files, and the current picture taken as an image: done
     ([changelog](changelog.md)). Not tried: a phone, scripts that need `textshaping` in a cue. Left, if asked for:
     italics (the themes' fonts have none), WebVTT's places and styles. *Decided* 2026-12-26: `subtitles` stays files
     only (imlui has no HTTP of its own), not a URL for now.
3. **Decoding on the GPU** (*decided* 2026-12-25: the GPU's decoder is the default, the software one is the backup
   it falls to by itself). First the decoding itself, the pictures still copied to memory; pictures that stay on the
   GPU up to the screen are a second step, looked into per renderer before it is built.
   - Windows: done ([changelog](changelog.md),
     [how](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)). Tried with an NVIDIA GPU:
     H.264, VP9 and AV1, 8 and 10 bits, up to 4K. Not tried: HEVC (it needs its Store extension), an Intel or a Qualcomm
     GPU, a remote session, a virtual machine, a driver really updated while a video plays (a removed device stands for
     it).
   - **Linux**: done ([changelog](changelog.md)), VA-API and NVIDIA's own decoder. Run on real GPUs, but in WSL2
     only: NVIDIA's through its Linux library, VA-API on an NVIDIA and an AMD one through Mesa's driver over Direct3D 12
     (where the AMD one gave wrong pictures for a 10-bit AV1 clip, in FFmpeg's own program too). Not tried: a real Linux
     desktop with Intel's or Mesa's own VA-API drivers, VA-API through the X server ([how to](development.md#building-on-linux)).
   - **Android** asks for the device's decoder first already, and the browser chooses its own. Open on Android: a
     device whose decoder takes a 10-bit video but doesn't give 10 bits into memory gets Android's software decoder,
     when that gives them, before its own with 8 bits: the better colors rather than the GPU. Tried on the
     API 36 emulator, not on a phone. Nor is what a phone's maker says of its decoders, which `decoding` tells.
   - **Slow decoding in software**: Android's decoder leaves pictures out and lets the sound go on
     ([how](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)). Windows' and Linux' don't
     follow the player's `Pace` yet: a video too large for the processor plays slower than it should there, sound and all.
     What Android does with a codec that gives no pictures was tried on the emulators, not on a phone.
   - **Without the copy, on Linux** (looked into, not built): OpenGL, the default there, can draw a VA-API picture as it is
     (DRM PRIME to an `EGLImage`) when the window's context is EGL's, as on Wayland; SDL makes a GLX one on X11
     unless told otherwise. SDL_GPU can't: its public API takes no texture, memory or handle from outside.
   - **Without the copy, on Windows** (looked into, not built): SDL_GPU's public API (3.4.20) takes no texture from
     outside and gives neither its device nor its textures out, so neither Direct3D 12 nor Vulkan can show a decoder's
     picture without a change to SDL; OpenGL could (`WGL_NV_DX_interop2`). On Android the same holds for Vulkan, its
     default; OpenGL ES could, and a layer of the system's under the UI (`ASurfaceControl`) needs neither.
   - **The colors in a shader** (*decided* 2026-12-26: an internal hook in the renderers, no Lua API for shaders), fed
     the decoder's NV12 or P010, before any picture stays on the GPU. On the CPU they took 6 ms a picture in 1080p, 19 ms in
     4K and 110 ms in 4K HDR (measured alone, on Windows).
     - Windows: done ([changelog](changelog.md), [how](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)) on Direct3D 12, Vulkan and
       OpenGL. Tried on an NVIDIA GPU only.
     - **Linux**: done ([changelog](changelog.md)). Tried in WSL2 only, on OpenGL: Mesa's software renderer, and an AMD and
       an NVIDIA GPU through Mesa's driver over Direct3D 12. Not tried: Vulkan (it doesn't start there), a real Linux
       desktop with Mesa's own drivers or NVIDIA's.
     - Android: done ([changelog](changelog.md)) on Vulkan and OpenGL ES 3.0, 8 and 10 bits. Tried on the emulators
       (Android 16; Android 10 with Vulkan alone) and on one phone (arm64, 2026-12-26: its videos look right). Not
       tried: other makers' decoders and GPUs, 10 bits and HDR on a phone. **Odd sizes**: Android 16's software codecs leave the last column and row of U and V of a
       161 x 91 picture unwritten, mostly 0, which tints its right and lower edge, on the CPU as in the shader; Android
       10's emulator gives a buffer too short for a VP8 one of that size, an error.
     - Nothing to do in a browser: its picture comes in RGB. Not on Metal: the shader would need a form for it.
4. **Streaming** (HLS, DASH): **not built now, decided 2026-12-26**, after a look with public test streams. [What plays
   today](elements.md#video) is in the reference. The ways, if it is ever asked for:
   - **Windows** by the system's own player (`AdaptiveMediaSource`, tried: HLS and DASH, VOD and live, quality adapting;
     a second `Playback` as the web's, its sound outside the mixer).
   - **The web** needs only tests and what tells a live stream.
   - **Android**'s `MediaPlayer` plays only HLS of MPEG-2 TS; the rest needs ExoPlayer, a dependency of megabytes.
   - An HLS client of imlui's own isn't worth it (HTTP on every platform, which imlui doesn't have).

Found by using `Video` and the audio feature from an app (2026-12-25), what is left:

- **Ogg Opus on Windows**: neither Media Foundation nor imlui has a decoder for it; `onError` says so.
- **URLs in `AudioPlayer` and `playSound`**: they take resources and full paths; `Video` plays a sound's URL.
- Smaller: no mouse-idle event or cursor hiding for an app's own full screen (`Video`'s has both); no title or artist
  tags.

Found by an app made for a desktop and a phone (2026-12-26), reported, not looked into:

- **A `contextMenu` on a `Box` with layers never opens** over a later layer (a right click does nothing, a long press
  ends as a click): `Renderer::contextMenu` asks `IsItemHovered`, and later layers are child windows.
- **An anchored menu stops at 8 rows and a finger can't scroll it**, so on a phone the rows after them can't be reached.
- **`onAudioDevicesChanged` polls on Android**: a probe of the output every 2 s in the log, for a list that never changes.
- **`pickSaveFile` ignores `name` on Android**: the file is called "(invalid)".
- **A file from Android's picker** has no readable name, and its leave ends with the run.
- **A menu bar's titles** are 16 dp times `fontScale`, with no token or prop; a `MenuBar` doesn't follow `visible`.
- **Subtitles can't be raised** above an app's own full-screen controls.
- **A UI test can't right-click**, nor find the items of a `contextMenu`.
- **Not in Lua**: the mouse wheel as a signal, hiding the pointer, `onDoubleClicked`, a window always on top.
- **On the API 29 emulator with SwiftShader no renderer starts** (no Vulkan, then `EGL_BAD_CONFIG`), and the app exits.
- **"graphics device was lost"** is logged each time an Android app comes back from the background; it recovers.
- **`http://` addresses** don't play on Android without the manifest's leave for cleartext; `https://` does.

Seen while fixing the rest of that list (2026-12-25), not changed; where it says "read", it comes from the code and
wasn't run:

- **Fullscreen on Windows** covers the monitor exactly, as SDL's own does: whether SDL's would now do as well as
  imlui's borderless window (which restores the place, size and maximized state itself) wasn't compared, nor was
  Alt+Tab, an overlay or the taskbar tried with the window in front.
- **A focused `Slider`, `Chip` or `Calendar` keeps its keys with modifiers too**: a `Shortcut` on Ctrl+Left doesn't fire
  and the slider steps, even after a click, where the `Shortcut` should come first.

## Text shaping

The optional feature [`textshaping`](features.md#textshaping) shapes and
reorders displayed text with HarfBuzz and SheenBidi (Arabic joins, Hebrew reads right to left inside English and the
other way, Devanagari's signs reorder and stack, joined emoji are one glyph and a variation selector picks the emoji or
the text look), through a hook in the core (`imlui.text.shaping`) and a hidden glyph font per face, with no change to
ImGui. How it works:
[Architecture](architecture.md#text-shaping-feature-srcimluifeaturestextshaping-target-imluifeature_textshaping).
Text, labels and buttons, tooltips, a Canvas's text and the snackbar are shaped, measured, wrapped and cut alike. A
`TextField` and a `TextArea` edit on the shaper's lines: the caret, the hit testing and the selection (two rectangles
where a selection crosses a change of direction) are where the shaper draws ([text editor](#text-editor)); a joined
emoji is one step of the caret, one Backspace or Delete and one unit of a selection. Rich text (a `Text` with `spans`
or `format = "markdown"`, selectable text, a `ListItem`'s `spans` and `supportingSpans`) is shaped part by part
(`imlui.text.text_layout`): a part the shaper takes wraps between its clusters and each of its pieces on a line is
drawn, measured and hit as the shaper draws it, so a joined emoji is one glyph, wrapping and the ellipsis never split
it, and a selection, a hit, a double click and Shift + an arrow take it whole.

Left:

- **Rich text across parts**: the parts of a line are put left to right in their order, so a right-to-left sentence
  whose words are in several parts (a bold Hebrew word in Hebrew text) has them in the wrong order; inside a part the
  shaper orders it. Each part's piece on a line finds its own direction. A joined emoji split between two parts is
  drawn as its pieces. A shaped part's line longer than 512 bytes is drawn whole every frame, where ImGui's text draws
  only what is in the view's width.
- **Right-to-left layout**: mirroring rows, alignment and icons for a right-to-left language; a Hebrew or Arabic line
  is still drawn from the left edge.
- **A wrapped paragraph's direction**: each wrapped line finds its own direction from its first strong letter, where
  the bidi algorithm takes the paragraph's.
- **ImGui's own widgets** (`Link`'s `TextLinkOpenURL`) and a **terminal**'s cells (the terminal draws characters).
- **Fonts**: none of the bundled faces has Arabic, Hebrew or Devanagari; an app names fonts that have them in the
  theme's `fallback` ([Fonts](theming.md#fonts)). *Decided*: it stays so; imlui doesn't look for a system font for a
  script by itself and bundles no font per script.

## Text editor

imlui's own text editor, in place of ImGui's `InputText`. Done: an editable text without drawing
(`imlui.text.edit_buffer`), its layout in one font (`imlui.text.edit_layout`, the shaper's carets, hit testing and
selection rectangles on a shaped line, several on a line in bidi text), the single-line editor and the multi-line one
(`imlui.widgets.text_editor`): every skin's `TextField` and `TextArea`, a `SpinBox`'s number and the time picker's
boxes use it, with `InputText`'s behaviour, each line drawn as it was measured (shaped or not); a `TextArea` wraps
long lines by default, its lines the design's line height apart, scrolled in its own view (Up/Down, Page Up/Down, the
mouse and a finger); in a terminal a wide character (CJK, emoji) takes two cells, the caret after it two on. An input
method's composition shows in the field, underlined, until it is committed (SDL's text editing events; the system
draws none). The `ColorPicker`'s picker is imlui's own (`widgets::colorPicker`, drawn as ImGui's `ColorPicker4` was),
so no element uses `InputText` and a ship build doesn't link `InputTextEx`. The old path is gone:
`imlui.input.text_edit_state` and the web keyboard's mirror answer for imlui's editor only, and the `imgui` module no
longer exports ImGui's text inputs (`InputText`, `InputScalar`, `SliderFloat`, `DragFloat`, `ColorEdit4`, ... whose
Ctrl + click or inputs reach `InputText`). What is left of `InputText` is the `ImGuiDemo` element's demo window (dev
builds only), which keeps a hardware keyboard on the desktop and nothing of imlui's own
([ImGuiDemo](elements.md#imguidemo)). `imlui.input.text_edit_state` tells the keyboard modules, the web keyboard's
mirror and the focus about the field being edited
([Architecture](architecture.md#widgets-srcimluiwidgets-namespace-imluiwidgets)). The Lua API on `TextField` and
`TextArea` ([Elements](elements.md#textfield--textarea)): the selection (`selectionStart`, `selectionEnd`, two-way, in
Lua's 1-based inclusive bytes; `select(from, to)`, its order putting the caret at either end; `onSelectionChanged`),
`maxLength` (code points), `inputFilter` (a function asked for each character typed or pasted) and `undo()` / `redo()`
with `canUndo` / `canRedo`; the field keeps its buffer (text, selection, history) while it lives, so an Undo button
works after the editing ended.

Left, in order:

- **Platforms**: tried by hand (2026-12-21) in a test app with a `TextField` of each kind, a `TextArea`, a
  `SpinBox` and a `ColorPicker`, besides each platform's tests. **Linux** (WSL, X11, Clang 22): the headless tests
  and, in a terminal (tmux), typing with wide characters, selecting, copy and paste, Enter to the next field, the
  `TextArea` wrapping and following its caret, the `SpinBox`. **Web**, desktop Chrome (headless, driven through its
  DevTools protocol): the mouse and the keys, the clipboard, the `TextArea`, the `SpinBox`, the picker; with touch
  emulation the page's field (its `inputmode`, `enterkeyhint`), typed and replaced words and a long press.
  **Android**, the emulator (API 36, x86_64, Gboard): each field's keyboard and action key, Next and Done, typing and
  suggestions, a tap and a long press, the keyboard reveal, a finger scrolling a `TextArea`, the number pad, the
  picker by a finger. **A phone's browser**: Chrome in that emulator, the same. Three fixes came of it (a finger
  scrolling a `TextArea` moved its caret, a finger's drag on the picker scrolled the page, a long press in Chrome on
  Android ended the editing). Not verified: real phones and tablets (only the emulator),
  a real IME on any platform (the composition is tested with synthetic events only), Wayland, a hardware keyboard on
  a phone. Android's keyboards and a phone's browser compose too, but send it as typed text (SDL's input connection,
  the page's field): showing their word being composed underlined would need the activity's and the page's side to
  report it.
- **Right-to-left editing**: a right-to-left paragraph laid out from the right (see
  [Right-to-left layout](#text-shaping)); the [`textshaping`](#text-shaping) feature's caret, selection and hit
  testing are done.

## Next

Follow-ups not scheduled yet:

- **Shaders of an app's own** (asked for 2026-12-29, for a camera's effects first; proposed, the design is not
  reviewed): the app writes a `.slang` file, its CMake compiles it as imlui's own are compiled
  ([development.md](development.md)), and Lua names it on an element with its parameters as props. It opens what is
  internal today: the shader build step and the renderers' hook that draws a rectangle with a shader. First step: an
  effect on what is shown (`Camera`, `Image`, `Video`). Larger, later: the same effect in a photo and a recording,
  which are made from the camera's frames and not from the screen. Not in a terminal, and nothing is compiled while the
  app runs.

- **Emoji, left after [color emoji on Windows](theming.md#fonts):** joined sequences (families and other zero width
  joiner sequences, flags, skin tones, keycaps) are one glyph, and a variation selector chooses between a character's
  text and emoji look, only with the [`textshaping` feature](#text-shaping) (in rich text and the editors too). COLR
  version 1 gradients, bitmap (CBDT, sbix) and SVG emoji fonts aren't drawn, and only Windows has an emoji font by
  default: Android (Noto Color Emoji is CBDT), Linux and the web have none; there an app names
  [`FEATURES twemoji`](features.md#twemoji), whose font has Emoji 14 and older (Emoji 15 and later come from the
  system's font, where there is one).

- **Keys, left after the [`Shortcut`](elements.md#shortcut) element and [`KeyHints`](elements.md#keyhints):** two OS
  windows are untested (the headless harness opens one: each viewport's content is a layer of its own, and the
  focused one's counts).
- [The terminal](terminal.md#what-doesnt-show): images. An `Image` shows its `alt` text there; whether to draw it in
  half blocks is undecided.
- **clang-tidy 22.1.7 crashes** in `readability-identifier-naming` on some modules, depending on the build and even on
  the length of its folder's path (see [Development](development.md#clang-tidy-and-clice)). An open LLVM issue covers
  this kind of crash, [#221463](https://github.com/llvm/llvm-project/issues/221463). The cause, traced on Linux, was posted there as a
  [comment](https://github.com/llvm/llvm-project/issues/221463#issuecomment-8264473015) (the text is in
  [the repro's folder](../tools/repro/clang-tidy-identifier-naming/README.md)). Left: check again with the next LLVM
  release.
- **clang makes a module's internal variables again in an importer** (seen on Linux with 20.1.8,
  21.1.8 and 22.1.7, on Windows with 22.1.7, and an earlier form there with 23.1.7; 18.1.8 is right). It needs a full
  BMI (`--precompile`, what CMake runs for an installed package's modules) and a call of a function whose own body uses
  a variable with internal linkage and a dynamic initializer or a destructor. The importer then has a copy of the
  variable and runs its initializer again, and the copies of two modules clash when their names are the same. imlui
  keeps such names unique ([code
  style](../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment)), which avoids the clash and
  not the second initializer. imlui's own variables were [looked through](../tools/repro/anon-namespace-mangling/AUDIT.md):
  of 159, 71 are copied into a file of an installed imlui's consumer that calls a function that uses them, and none does
  harm there (empty containers, no registration, no lock); 88 aren't copied, all `registerCache` variables among them.
  No code needs to change; the audit has the patterns for a variable whose copy would do harm. Reported as
  [llvm/llvm-project #257904](https://github.com/llvm/llvm-project/issues/257904) (the text is in
  [the repro's folder](../tools/repro/anon-namespace-mangling/README.md)). Left: try it on clang's trunk, and check
  again with the next LLVM release.
- **SDL's fixes for Android.** imlui vendors SDL 3.4.20 and works around three of its bugs. When SDL is updated past the
  fixes (3.6, by its milestone), remove two of the workarounds:
  - `SdlWindow` ignoring `SDL_EVENT_RENDER_DEVICE_RESET` for a window without OpenGL
    (`src/imlui/features/gui/sdl_window.cppm`), fixed by SDL's commit `5e2f8adce9` (in the 3.5.2 preview, not in 3.4.22);
  - never opening a `content://` address with SDL (`src/wrap/file_address.cppm`), fixed by
    [PR #15691](https://github.com/libsdl-org/SDL/pull/15691) (on SDL's main, not in 3.5.2). `ContentFile` also gives the
    error's text: see first what would be lost.

  Check the third again: the lost Vulkan surface that is destroyed twice
  (`src/imlui/features/gui/surface_claim.cppm`) is still in SDL's main (2026-12-31;
  [#16878](https://github.com/libsdl-org/SDL/issues/16878) was closed, and
  [PR #16892](https://github.com/libsdl-org/SDL/pull/16892) wasn't merged). SDL takes no bug reports or pull requests
  written by an AI (its `AGENTS.md`), so a report has to be a person's own, with a crash log and a program that shows it.
- CI on more platforms: [CI](development.md#continuous-integration) runs `tools/check.ps1` on Windows and on Linux
  (clang with libc++, the leak suite and LeakSanitizer included). Left, on Linux: the window tests made blocking once
  they have passed on the runner for a while, the SDL_GPU ones under Mesa's lavapipe (SDL_GPU finds no Vulkan device
  under Xvfb), the runner's size budget entry ([above](#smaller-binaries-and-optional-features)), and libstdc++'s
  `std` module. `ui_tests.watch_failing`, which CI leaves out under llvmpipe, needs no paced frames any more: to be run
  there again.
- **Permissions on Linux.** [`permission()`, `requestPermission()` and `openAppSettings()`](lua-api.md#permissions)
  ask the OS on Android and read the privacy settings on Windows; elsewhere every name is granted. Left: Linux (the
  XDG desktop portals for the camera and location in a Flatpak or Snap sandbox).
- **Notifications beyond the subset.** [`notify`, `cancelNotification` and `onNotification`](lua-api.md#notifications)
  show, replace, cancel and hear taps on Windows, Android and Linux, for the run that showed them. Left: scheduled
  notifications (a time, repeating), actions (buttons, a reply field), launching a closed app by a tap with its payload
  (Windows' COM activator or protocol launch, Android's `PendingIntent` extras read at start, Linux's activation
  through the desktop entry), and images and progress. On Android, a group of imlui's own with a summary, so a tap on the collapsed bundle (now
  Android's summary: no tap reported, all cleared) at least keeps the notifications.
- **High contrast and reduced motion on Linux** ([High contrast](theming.md#high-contrast)): read them there (the
  desktop portal's `org.freedesktop.appearance` `contrast` and GNOME's `enable-animations`). Until then a theme there
  sets `highContrast` and `reducedMotion` itself.
- **Accessibility** (deferred: not planned for now). imlui exposes nothing to screen readers: Dear ImGui keeps no
  accessibility tree, so a screen reader sees an empty window. The plan, if it is taken up: each element type declares
  a role, a name and its states (`TypeBuilder` gains them, the built-in elements fill them in, Lua can override them
  per element: `accessibleName`, `accessibleRole`), the renderer builds a tree of the rendered elements every rendered
  frame with their laid out rects, and imlui hands it to the OS's own interface itself, with no library in between
  (UI Automation on Windows first, AT-SPI on Linux), and turns its actions (focus, click, set value, scroll into view)
  into input. Open questions: culled children (a screen reader expects the whole list), `Canvas`
  content, and ImGui widgets that own their own text (`TextField`, tables).
- **Build and frame costs.** What was tried and measured on an element's build, the per-child checks, the standard
  globals in bindings and steady frames, and why the rest stays as it is: [Tried and
  measured](development.md#tried-and-measured). Open: `ui.__load`'s collector pause checks the heap only when an
  element is built, so a script's top level that makes a lot of garbage with no element built in between grows the
  heap until the next one or the load's end (a count hook would catch it, but slows every instruction while set).
- Docking look, left after the skin drew the dock areas ([Theming](theming.md#docking)): a floating group of docked
  windows that is an OS window of its own is one square pane group on the app's background (its corners the OS's);
  ImGui's tab-bar scroll arrows (a bar too narrow for its tabs) keep ImGui's glyphs, transparent when hovered; a
  window docked by a drag shows ImGui's own tab for its first frame; ImGui's dock tab bar is the frame height (32dp
  under Material), not Material's 48dp tab, and ImGui sizes each tab for its own font, so a label is centered in it
  rather than padded by the design's metrics; the hidden tab bar's corner triangle is invisible (dragging that corner
  still undocks).
- **SDL_GPU and the other platforms** ([Renderers](architecture.md#renderers)): run SDL_GPU on Linux (Vulkan; Wayland
  and X11); it's been run on Windows and Android only. [Android](getting-started.md#android) builds, packages and runs on the
  emulator; left: real devices. SDL's surface counts the system gestures' insets in the safe area and `ImluiActivity`
  filters them out, which SDL could do itself one day. Pen and touch input (touch scrolling with
  fling, nested scrolling and overscroll, `Canvas` pointer, hover and gesture events with every pen axis, a zoomable
  `ScrollView`) was verified through injected events only; left: checking it on real hardware (the SDL event
  translation, the feel of the fling, the rubber band and the spring, and which axes real pens report).
- Windows without the system title bar ([Architecture](architecture.md#windows-without-a-title-bar)), left after
  `titleBar = false` and `TitleBar` landed: the system menu on Alt+Space and a right click on the bar (the OS shows it
  for `HTCAPTION`, untested), and the bar's accessibility (a screen reader sees no caption buttons). Linux (X11, Wayland's
  client-side decorations) is untested: SDL makes the window borderless with the same hit test there.

## Kept as designed

- A saved dock layout keeps the name of a window that no longer exists until `resetLayout()`: it can't be told from a
  closed window's, which keeps its place. An app that docks windows under ever-new names collects them there.
- `onFrame` callbacks run only on rendered frames (rendering is on demand); use `ui.requestFrame()`, a timer or
  `Canvas { animated = true }` for self-changing state.
- `ui.scheme()` returns a fresh copy of the 42 roles each call, so a script that changes its copy changes nothing
  else. It costs 1.5 µs in a release build (a role's name as a color, or `color.resolve("primary")`: 0.2 µs), so a
  hundred bindings that call it take 0.15 ms of a frame.
- The text caret asks for a frame at each blink, on and off (`widgets::secondsToCaretBlink`), so a field idling with the
  focus renders two frames every 1.2 s.
- The first emoji on Windows reads and checks the 13 MB Segoe UI Emoji in the frame that draws it
  ([Architecture](architecture.md#resources)): 14 to 16 ms, once a run (a release build). A read in the background was
  built and measured (2026-12-23) and not taken: it added 32 KB to every program, and the emoji came a frame or two
  after a blank of another width, which showed more than the pause.
- Monitor DPI changes are handled but can't be verified on a single-monitor 100 % setup.
- Injected mouse positions are overridden by the real cursor while the window is focused and the cursor is
  outside it (ImGui's SDL backend reads the global mouse then). The UI tests' watch mode works around it (it keeps
  the OS pointer at the injected position, see [Watching tests](ui-tests.md#watching-tests)); other code that injects
  mouse input into a focused window still meets it.
- Optional features are explicit, like skins: an app gets only the `FEATURES` it names, and none named is the core
  alone ([Optional features](features.md)). Tools for the app's developer stay in the core whatever their size
  ([What becomes a feature](features.md#what-becomes-a-feature)).
- macOS and iOS aren't supported for now, so this page lists no work for them; the code paths and the notes about
  them in the other pages stay as they are.
- A window without the system title bar shows no Windows 11 **snap layouts** flyout over its maximize button, and
  that isn't planned: `WM_NCHITTEST` would have to answer `HTMAXBUTTON` there, which SDL's hit test can't return (its
  results are the caption, the edges and the client), so it would take a window procedure of our own around SDL's.
  Win+Z still opens the flyout.
