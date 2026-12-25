// Tests for the edit lists of an MP4 (imlui.features.video.mp4_edits): when each track is due in the clips of data/ and
// in files made up here, both versions of the boxes, and files that are cut short, damaged or made to do harm.
#include <gtest/gtest.h>

import std;

import imlui.features.video.mp4_edits;

using namespace imlui::video;

namespace {

using Mp4Bytes = std::vector<std::uint8_t>;

Mp4Bytes bigEndianBytes(std::uint64_t value, int count) {
    Mp4Bytes out;
    for (int i = count - 1; i >= 0; --i)
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    return out;
}
Mp4Bytes joined(std::initializer_list<Mp4Bytes> parts) {
    Mp4Bytes out;
    for (const Mp4Bytes& part : parts)
        out.insert(out.end(), part.begin(), part.end());
    return out;
}
Mp4Bytes n32(std::int64_t value) { return bigEndianBytes(static_cast<std::uint64_t>(value), 4); }
Mp4Bytes n64(std::int64_t value) { return bigEndianBytes(static_cast<std::uint64_t>(value), 8); }

Mp4Bytes box(std::string_view type, const Mp4Bytes& inside) {
    return joined({n32(std::ssize(inside) + 8), Mp4Bytes{type.begin(), type.end()}, inside});
}

struct MadeEdit {
    std::int64_t length; ///< in the movie's 1000 a second
    std::int64_t from;   ///< in the track's own; -1: empty
};
struct MadeTrack {
    std::string_view kind = "vide";
    std::uint32_t scale = 15360;
    std::vector<MadeEdit> edits{};
    std::vector<std::pair<std::int64_t, std::int64_t>> lengths{{30, 512}}; ///< how many samples, each how long
    std::vector<std::pair<std::int64_t, std::int64_t>> later{};
    bool wide = false; ///< version 1 boxes
    bool enabled = true;
};

Mp4Bytes runs(const std::vector<std::pair<std::int64_t, std::int64_t>>& of) {
    Mp4Bytes out = joined({n32(0), n32(std::ssize(of))});
    for (const auto& [count, value] : of)
        out = joined({out, n32(count), n32(value)});
    return out;
}

Mp4Bytes makeTrack(const MadeTrack& t) {
    const Mp4Bytes version = n32(t.wide ? 1 << 24 : 0);
    const Mp4Bytes dates(t.wide ? 16 : 8, 0);
    Mp4Bytes list = joined({version, n32(std::ssize(t.edits))});
    for (const MadeEdit& edit : t.edits)
        list = t.wide ? joined({list, n64(edit.length), n64(edit.from), n32(1 << 16)})
                      : joined({list, n32(edit.length), n32(edit.from), n32(1 << 16)});
    const Mp4Bytes table =
        box("stbl", joined({box("stts", runs(t.lengths)), t.later.empty() ? Mp4Bytes{} : box("ctts", runs(t.later))}));
    const Mp4Bytes media =
        box("mdia", joined({box("mdhd", joined({version, dates, n32(t.scale), n64(0), n64(0)})),
                            box("hdlr", joined({n32(0), n32(0), Mp4Bytes{t.kind.begin(), t.kind.end()}, n64(0)})),
                            box("minf", table)}));
    const Mp4Bytes header = box("tkhd", joined({n32((t.wide ? 1 << 24 : 0) | (t.enabled ? 3 : 2)), Mp4Bytes(80, 0)}));
    return box("trak", joined({header, t.edits.empty() ? Mp4Bytes{} : box("edts", box("elst", list)), media}));
}

Mp4Bytes makeFile(std::initializer_list<MadeTrack> tracks) {
    Mp4Bytes movie = box("mvhd", joined({n32(0), n64(0), n32(1000), Mp4Bytes(80, 0)}));
    for (const MadeTrack& t : tracks)
        movie = joined({movie, makeTrack(t)});
    return joined({box("ftyp", {'i', 's', 'o', 'm', 0, 0, 2, 0}), box("moov", movie), box("mdat", Mp4Bytes(64, 7))});
}

/// Reads `bytes`; a read outside them fails the test.
Mp4Starts startsIn(const Mp4Bytes& bytes, Mp4Index index = Mp4Index::Anywhere) {
    int reads = 0;
    const auto starts = mp4Starts(
        bytes.size(),
        [&](std::uint64_t offset, std::span<std::uint8_t> out) {
            ++reads;
            const bool inside = offset <= bytes.size() && out.size() <= bytes.size() - offset;
            EXPECT_TRUE(inside) << offset << " + " << out.size() << " of " << bytes.size();
            if (inside) std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
            return inside;
        },
        index);
    EXPECT_LT(reads, 10000);
    return starts;
}

Mp4Bytes clip(const char* name) {
    std::ifstream in{std::filesystem::path{IMLUI_VIDEO_TEST_DATA} / name, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}

/// What an encoder with 2 B-frames writes: the first picture shown is stored 1024 late, and the sound's first 1024
/// samples prime its codec.
const MadeTrack bPictures{.edits = {{.length = 1000, .from = 1024}},
                          .later = {{1, 1024}, {1, 2560}, {1, 1024}, {1, 0}, {26, 1024}}};
const MadeTrack aacSound{
    .kind = "soun", .scale = 48000, .edits = {{.length = 1000, .from = 1024}}, .lengths = {{47, 1024}}};

} // namespace

TEST(VideoMp4Edits, WhenTheClipsStart) {
    const Mp4Starts b = startsIn(clip("bframes.mp4"));
    ASSERT_TRUE(b.video && b.sounds.size() == 1 && b.sounds[0]);
    EXPECT_NEAR(*b.video, 0, 1e-6);
    EXPECT_NEAR(*b.sounds[0], -1024.0 / 44100, 1e-6);
    // Cut between two key frames: the first picture due isn't the first there is.
    const Mp4Starts cut = startsIn(clip("cut.mp4"));
    ASSERT_TRUE(cut.video && cut.sounds.size() == 1 && cut.sounds[0]);
    EXPECT_NEAR(*cut.video, -1.0 / 30, 1e-6);
    EXPECT_NEAR(*cut.sounds[0], -4724.0 / 44100, 1e-3);
    const Mp4Starts tracks = startsIn(clip("tracks.mp4"));
    ASSERT_TRUE(tracks.sounds.size() == 2 && tracks.sounds[0] && tracks.sounds[1]);
    EXPECT_NEAR(*tracks.sounds[0], -1024.0 / 48000, 1e-6);
    EXPECT_NEAR(*tracks.sounds[1], -1024.0 / 44100, 1e-6);
    EXPECT_EQ(tracks.defaultSound, 1U);
    const Mp4Starts ogg = startsIn(clip("tone.ogg"));
    EXPECT_FALSE(ogg.video || !ogg.sounds.empty());
}

TEST(VideoMp4Edits, BothVersionsOfTheBoxes) {
    for (const bool wide : {false, true}) {
        MadeTrack pictures = bPictures;
        MadeTrack sound = aacSound;
        pictures.wide = sound.wide = wide;
        const Mp4Starts starts = startsIn(makeFile({pictures, sound}));
        ASSERT_TRUE(starts.video && starts.sounds.size() == 1 && starts.sounds[0]) << wide;
        EXPECT_NEAR(*starts.video, 0, 1e-9);
        EXPECT_NEAR(*starts.sounds[0], -1024.0 / 48000, 1e-9);
    }
}

TEST(VideoMp4Edits, EmptyEditsAndNone) {
    MadeTrack late = bPictures;
    late.edits = {{.length = 250, .from = -1}, {.length = 50, .from = -1}, {.length = 1000, .from = 1024}};
    auto starts = startsIn(makeFile({late}));
    ASSERT_TRUE(starts.video);
    EXPECT_NEAR(*starts.video, 0.3, 1e-9);
    late.edits = {{.length = 250, .from = -1}};
    EXPECT_FALSE(startsIn(makeFile({late})).video) << "nothing of it is shown";
    late.edits.clear();
    EXPECT_FALSE(startsIn(makeFile({late})).video);
    // Of the pictures the first track is played, of the sounds any.
    MadeTrack unedited = aacSound;
    unedited.edits.clear();
    starts = startsIn(makeFile({MadeTrack{}, unedited, bPictures, aacSound}));
    EXPECT_FALSE(starts.video);
    ASSERT_EQ(starts.sounds.size(), 2U);
    EXPECT_FALSE(starts.sounds[0]);
    EXPECT_TRUE(starts.sounds[1]);
    // No samples in the index: they are in fragments.
    MadeTrack fragmented = bPictures;
    fragmented.lengths.clear();
    EXPECT_FALSE(startsIn(makeFile({fragmented})).video);
}

TEST(VideoMp4Edits, TheSoundThatIsSwitchedOn) {
    MadeTrack off = aacSound;
    off.enabled = false;
    EXPECT_EQ(startsIn(makeFile({off, bPictures, off, aacSound, aacSound})).defaultSound, 2U);
    EXPECT_FALSE(startsIn(makeFile({bPictures, off})).defaultSound);
    EXPECT_FALSE(startsIn(makeFile({bPictures})).defaultSound);
}

TEST(VideoMp4Edits, NotBehindTheMediaOnAServer) {
    const Mp4Bytes file = makeFile({bPictures});
    EXPECT_TRUE(startsIn(file, Mp4Index::BeforeMedia).video);
    const Mp4Bytes behind = joined({box("ftyp", n64(0)), box("mdat", n64(0)), Mp4Bytes{file.begin() + 16, file.end()}});
    EXPECT_TRUE(startsIn(behind).video);
    EXPECT_FALSE(startsIn(behind, Mp4Index::BeforeMedia).video);
}

// Cut off anywhere: nothing is read past the end, and what is there is right or nothing.
TEST(VideoMp4Edits, FilesCutShort) {
    const Mp4Bytes whole = makeFile({bPictures, aacSound});
    for (std::size_t size = 0; size < whole.size(); ++size) {
        const Mp4Starts starts = startsIn({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)});
        if (starts.video) EXPECT_NEAR(*starts.video, 0, 1e-9) << size;
        if (HasFailure()) return;
    }
    const auto unreadable = [](std::uint64_t, std::span<std::uint8_t>) { return false; };
    EXPECT_FALSE(mp4Starts(1000, unreadable).video);
}

// Sizes and counts that lie, in every place of the file: no read outside it, no endless loop, no overflow.
TEST(VideoMp4Edits, FilesThatLie) {
    const Mp4Bytes whole = makeFile({bPictures, aacSound});
    constexpr std::array<std::uint32_t, 7> lies{0, 1, 7, 9, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF};
    for (std::size_t at = 0; at + 4 <= whole.size(); ++at)
        for (const std::uint32_t lie : lies) {
            Mp4Bytes bytes = whole;
            std::ranges::copy(n32(lie), bytes.begin() + static_cast<std::ptrdiff_t>(at));
            const Mp4Starts starts = startsIn(bytes);
            if (starts.video) EXPECT_TRUE(std::isfinite(*starts.video));
            if (HasFailure()) FAIL() << at << ": " << lie;
        }
    // Two at once, by a fixed seed.
    std::minstd_rand random{7};
    for (int i = 0; i < 20000 && !HasFailure(); ++i) {
        Mp4Bytes bytes = whole;
        for (int n = 0; n < 4; ++n)
            bytes[random() % bytes.size()] = static_cast<std::uint8_t>(random());
        (void)startsIn(bytes);
    }
    // A box of 64 bits whose end wraps around, and a million tiny ones.
    (void)startsIn(joined({box("ftyp", n64(0)), n32(1), Mp4Bytes{'m', 'o', 'o', 'v'}, n64(-1), Mp4Bytes(64, 0)}));
    Mp4Bytes tiny = box("ftyp", n64(0));
    for (int i = 0; i < 100000; ++i)
        tiny.insert(tiny.end(), {0, 0, 0, 8, 'f', 'r', 'e', 'e'});
    EXPECT_FALSE(startsIn(tiny).video);
}
