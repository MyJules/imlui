// imlui.runtime.id_map: the open-addressing map of the renderer's memos, the layout cache, the presence states and the
// culling pins. Lookups survive erasures, and the slots shrink once few entries are left.
#include <gtest/gtest.h>

import std;

import imlui.runtime.id_map;

using imlui::IdMap;

namespace {

/// Keys that land close together (consecutive addresses), as table and element addresses do.
std::uint64_t keyOf(std::size_t i) { return 0x10000 + i * 48; }

} // namespace

TEST(IdMapTest, FindsWhatIsLeftAfterErasures) {
    IdMap<int> map;
    for (std::size_t i = 0; i < 1000; ++i)
        map[keyOf(i)] = static_cast<int>(i);
    for (std::size_t i = 0; i < 1000; i += 3)
        map.erase(keyOf(i));
    map.eraseIf([](std::uint64_t, int v) { return v % 3 == 1; });
    EXPECT_EQ(map.size(), 333u);
    for (std::size_t i = 0; i < 1000; ++i) {
        const int* v = map.find(keyOf(i));
        if (i % 3 == 2) {
            ASSERT_TRUE(v) << i;
            EXPECT_EQ(*v, static_cast<int>(i));
        } else {
            EXPECT_FALSE(v) << i;
        }
    }
}

// A map that held a huge page doesn't keep its peak slots: eraseIf (the age sweeps) shrinks them to what is left.
TEST(IdMapTest, EraseIfGivesTheSlotsBack) {
    IdMap<std::array<double, 8>> map;
    for (std::size_t i = 0; i < 100'000; ++i)
        map[keyOf(i)][0] = static_cast<double>(i);
    const std::size_t peak = map.capacity();
    EXPECT_GE(peak, 200'000u);
    EXPECT_GE(map.bytes(), peak * sizeof(std::array<double, 8>));

    map.eraseIf([](std::uint64_t key, const std::array<double, 8>&) { return key >= keyOf(10); });
    EXPECT_EQ(map.size(), 10u);
    EXPECT_EQ(map.capacity(), 32u); // the next power of two at or above 2 * (10 + 1)
    EXPECT_LT(map.bytes(), peak * sizeof(std::array<double, 8>) / 1000);
    for (std::size_t i = 0; i < 10; ++i) {
        const auto* v = map.find(keyOf(i));
        ASSERT_TRUE(v) << i;
        EXPECT_EQ((*v)[0], static_cast<double>(i));
    }

    // Emptied, it keeps the smallest size.
    map.eraseIf([](std::uint64_t, const std::array<double, 8>&) { return true; });
    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.capacity(), IdMap<int>::minCapacity);
}

// One by one too (the presence states, the layout cache's LRU drops).
TEST(IdMapTest, EraseGivesTheSlotsBack) {
    IdMap<int> map;
    for (std::size_t i = 0; i < 100'000; ++i)
        map[keyOf(i)] = 1;
    for (std::size_t i = 10; i < 100'000; ++i)
        map.erase(keyOf(i));
    EXPECT_EQ(map.size(), 10u);
    EXPECT_LE(map.capacity(), 128u); // shrunk at an eighth full each time: at most 8 * 2 * 10 rounded up
    for (std::size_t i = 0; i < 10; ++i)
        EXPECT_TRUE(map.find(keyOf(i))) << i;
}

// At the boundary it doesn't shrink and grow by turns: after a shrink, it must lose half its entries again before the
// next one, or double before it grows.
TEST(IdMapTest, NoThrashAtTheBoundary) {
    IdMap<int> map;
    for (std::size_t i = 0; i < 1024; ++i)
        map[keyOf(i)] = 1;
    map.eraseIf([](std::uint64_t key, int) { return key >= keyOf(100); });
    const std::size_t fitted = map.capacity();
    EXPECT_EQ(fitted, 256u);
    for (int round = 0; round < 100; ++round) {
        map[keyOf(5000)] = 1; // one more, then one less
        map.erase(keyOf(5000));
        map.eraseIf([](std::uint64_t key, int) { return key == keyOf(6000); }); // erases nothing
        EXPECT_EQ(map.capacity(), fitted) << round;
    }
    // Up to the grow and back down: it grows once, and stays (an eighth full is far below).
    for (std::size_t i = 100; i < 128; ++i)
        map[keyOf(i)] = 1;
    EXPECT_EQ(map.capacity(), fitted);
    map[keyOf(128)] = 1;
    EXPECT_EQ(map.capacity(), 2 * fitted);
    map.erase(keyOf(128));
    map.eraseIf([](std::uint64_t key, int) { return key >= keyOf(100); });
    EXPECT_EQ(map.capacity(), 2 * fitted);
}
