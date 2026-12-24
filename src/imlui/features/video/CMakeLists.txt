# The video feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): C++ alone so far, what the coming Video and
# Camera elements show moving pictures with: a decoded frame (frame.cppm), its colors to RGBA (convert.cppm), the queue
# between a decoder's thread and the main one (queue.cppm) and what shows its frames in time (presenter.cppm). No files,
# no Lua names. DEPENDS audio: a video's sound goes through its mixer.
imlui_feature(video DEPENDS audio
              DESCRIPTION "moving pictures from C++, the base of a coming Video element (nothing for scripts yet)")

# imlui.features.video.platform's implementation for the platform (platform.cppm), with the modules.
target_sources(imlui_feature_video PRIVATE platform/other.cpp)
