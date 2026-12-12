// A program that links the audio feature with one format (AUDIO_FORMATS wav: imlui_set_audio_formats, tests/
// CMakeLists.txt): its generated linkedFormats() lists WAV alone, WAV decodes, and a file of another format is an error
// that names the AUDIO_FORMATS line, from the decoder and from playSound. Its link map holds none of the other formats'
// decoders (feature_isolation.audio_formats in tests/CMakeLists.txt).
#include <gtest/gtest.h>

import std;

import imlui.features.audio.decoders;
import imlui.features.audio.service;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.test.headless_frame;

using namespace imlui;
using namespace imlui::audio;

namespace {

const std::filesystem::path dataDir{IMLUI_AUDIO_TEST_DATA};

std::shared_ptr<const std::vector<std::byte>> readFile(const std::string& name) {
    std::ifstream in{dataDir / name, std::ios::binary};
    std::vector<char> chars{std::istreambuf_iterator<char>{in}, {}};
    auto bytes = std::make_shared<std::vector<std::byte>>(chars.size());
    std::memcpy(bytes->data(), chars.data(), chars.size());
    return bytes;
}

struct Unlinked {
    const char* file;
    const char* message;
};

constexpr std::array<Unlinked, 3> unlinked{{
    {"tone.ogg", "Ogg Vorbis isn't linked in this program: add ogg to its AUDIO_FORMATS"},
    {"tone.mp3", "MP3 isn't linked in this program: add mp3 to its AUDIO_FORMATS"},
    {"tone.flac", "FLAC isn't linked in this program: add flac to its AUDIO_FORMATS"},
}};

} // namespace

TEST(AudioFormats, TheProgramLinksTheFormatsItNamed) {
    ASSERT_EQ(linkedFormats().size(), 1u);
    EXPECT_EQ(linkedFormats().front().format, Format::Wav);
    auto wav = openDecoder(readFile("tone.wav"));
    ASSERT_TRUE(wav) << wav.error();
    EXPECT_EQ((*wav)->fileRate(), 22050);
}

TEST(AudioFormats, AFormatNotLinkedIsAnErrorThatNamesTheLine) {
    for (const Unlinked& u : unlinked) {
        auto decoder = openDecoder(readFile(u.file));
        ASSERT_FALSE(decoder) << u.file;
        EXPECT_TRUE(decoder.error().starts_with(u.message)) << decoder.error();
    }
}

TEST(AudioFormats, PlaySoundRaisesItAtTheCallersLine) {
    newState();
    setOffline(true);
    luaui::clearErrors();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dataDir));
    ASSERT_EQ(h.run("native.audioOffline(true)"), "");
    EXPECT_EQ(h.run("assert(playSound('tone.wav'))"), "");
    const std::string error = h.run("playSound('tone.flac')");
    EXPECT_TRUE(error.starts_with("test:1:") && error.contains(unlinked[2].message)) << error;
    newState();
}
