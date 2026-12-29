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

bool isWhole(const std::string& file) {
    return isWholeMp4(file.size(), [&](std::uint64_t offset, std::span<std::uint8_t> out) {
        if (offset + out.size() > file.size()) return false;
        std::memcpy(out.data(), file.data() + offset, out.size());
        return true;
    });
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
