// Tests for whether a written MP4 is all there (imlui.features.recording.whole_mp4).
#include <gtest/gtest.h>

import std;

import imlui.features.recording.whole_mp4;

using namespace imlui::recording;

namespace {

/// A box of `size` bytes, said to have `said`; `wide`: in 64 bits.
std::string mp4Box(std::string_view name, std::size_t size, std::uint64_t said, bool wide = false) {
    std::string box;
    const auto number = [&](std::uint64_t value, int bytes) {
        for (int i = bytes - 1; i >= 0; --i)
            box += static_cast<char>(value >> (i * 8) & 0xFFU);
    };
    number(wide ? 1 : said, 4);
    box += name;
    if (wide) number(said, 8);
    box.resize(size, 'x');
    return box;
}
std::string mp4Box(std::string_view name, std::size_t size) { return mp4Box(name, size, size); }

ReadBytes reading(const std::string& file) {
    return [&file](std::uint64_t offset, std::span<std::uint8_t> out) {
        if (offset + out.size() > file.size()) return false;
        std::memcpy(out.data(), file.data() + offset, out.size());
        return true;
    };
}
bool isWhole(const std::string& file) { return isWholeMp4(file.size(), reading(file)); }

/// An index whose header, of that version, says `length` ticks of `second` a second.
std::string mp4Index(int version, std::uint32_t second, std::uint32_t length) {
    std::string header = mp4Box("mvhd", version == 1 ? 120 : 108);
    const auto put = [&header](std::size_t at, std::uint32_t value) {
        for (std::size_t i = 0; i < 4; ++i)
            header[at + i] = static_cast<char>(value >> (24 - i * 8) & 0xFFU);
    };
    const std::size_t ticks = version == 1 ? 28 : 20;
    header[8] = static_cast<char>(version);
    put(ticks, second);
    if (version == 1) put(ticks + 4, 0);
    put(ticks + (version == 1 ? 8 : 4), length);
    const std::string tracks = mp4Box("trak", 40);
    return mp4Box("moov", 8, 8 + tracks.size() + header.size()) + tracks + header;
}

} // namespace

TEST(WholeMp4Test, HasItsIndexAndEndsWithItsLastBox) {
    const std::string file = mp4Box("ftyp", 24) + mp4Box("mdat", 500, 500, true) + mp4Box("moov", 90);
    EXPECT_TRUE(isWhole(file));
    for (std::size_t size = 0; size < file.size(); ++size)
        EXPECT_FALSE(isWhole(file.substr(0, size))) << size;
    EXPECT_FALSE(isWhole(file + "abc"));
}

TEST(WholeMp4Test, ABoxWithAWrongSizeIsNone) {
    EXPECT_FALSE(isWhole(mp4Box("ftyp", 24) + mp4Box("mdat", 100, 0) + mp4Box("moov", 90)));
    EXPECT_FALSE(isWhole(mp4Box("moov", 90) + mp4Box("mdat", 100, 7)));
    EXPECT_FALSE(isWhole(mp4Box("moov", 90) + mp4Box("mdat", 100, ~std::uint64_t{0}, true)));
}

TEST(WholeMp4Test, SaysHowLongItIs) {
    for (const int version : {0, 1}) {
        SCOPED_TRACE(version);
        const std::string file = mp4Box("mdat", 100) + mp4Index(version, 1000, 2500);
        EXPECT_EQ(lengthOfMp4(file.size(), reading(file)), 2.5);
        for (std::size_t size = 0; size < file.size(); ++size)
            EXPECT_EQ(lengthOfMp4(size, reading(file)), std::nullopt) << size;
        const std::string nonsense = mp4Index(version, 0, 2500);
        EXPECT_EQ(lengthOfMp4(nonsense.size(), reading(nonsense)), std::nullopt);
    }
    const std::string without = mp4Box("mdat", 100) + mp4Box("moov", 8);
    EXPECT_EQ(lengthOfMp4(without.size(), reading(without)), std::nullopt);
    EXPECT_EQ(lengthOfMp4("no such file.mp4"), std::nullopt);
}
