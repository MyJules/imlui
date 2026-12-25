// The terminal's output (encodeFrame, and Screen in a pseudo console) and input (InputParser, sendToImGui).
#include <gtest/gtest.h>

import std;
import imgui;
import imlui.testing.headless_frame;
import imlui.features.tui.cells;
import imlui.features.tui.colors;
import imlui.features.tui.input;
import imlui.features.tui.screen;
#ifdef IMLUI_TERMINAL_SCREEN_CHILD
import imlui.tests.terminal.pseudo_console;
#endif

using namespace imlui::terminal;

namespace {

// ------------------------------------------------------------------ a terminal that understands encodeFrame()

bool isWide(char32_t c) { return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x1F300 && c <= 0x1FAFF); }

class FakeTerminal {
public:
    FakeTerminal(int columns, int rows) : m_screen{columns, rows} {
        // What was there before: nothing a frame may rely on.
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < columns; ++x)
                m_screen.at(x, y) = {U'#', {1, 2, 3}, {4, 5, 6}, true};
    }

    void write(std::string_view bytes) {
        std::size_t i = 0;
        while (i < bytes.size()) {
            if (bytes[i] == '\x1b') {
                ASSERT_EQ(bytes.substr(i, 2), "\x1b[");
                std::size_t end = i + 2;
                while (end < bytes.size() && (bytes[end] < '@' || bytes[end] > '~'))
                    ++end;
                ASSERT_LT(end, bytes.size()) << "a sequence without an end";
                control(std::string{bytes.substr(i + 2, end - i - 2)}, bytes[end]);
                i = end + 1;
                continue;
            }
            const auto lead = static_cast<unsigned char>(bytes[i]);
            ASSERT_GE(lead, 0x20);
            const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            char32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
            for (std::size_t k = 1; k < length; ++k)
                c = (c << 6) | (static_cast<unsigned char>(bytes[i + k]) & 0x3Fu);
            put(c);
            i += length;
        }
        EXPECT_FALSE(m_synchronized);
    }

    /// Where it doesn't show `expected`; empty: it does.
    [[nodiscard]] std::string difference(const Grid& expected) const {
        for (int y = 0; y < expected.rows(); ++y) {
            for (int x = 0; x < expected.columns(); ++x) {
                const Cell& want = expected.at(x, y);
                const Cell& have = m_screen.at(x, y);
                const bool styled = want.ch != U' ' && want.ch != 0;
                if (want.ch != have.ch || want.bg != have.bg ||
                    (styled && (want.fg != have.fg || want.bold != have.bold)))
                    return std::format("cell {},{}: U+{:04X}, expected U+{:04X}", x, y,
                                       static_cast<std::uint32_t>(have.ch), static_cast<std::uint32_t>(want.ch));
            }
        }
        if (m_cursorShown != expected.cursor.has_value()) return "the cursor's visibility";
        if (expected.cursor && *expected.cursor != std::pair{m_x, m_y}) return "the cursor's place";
        return {};
    }

    [[nodiscard]] const Grid& screen() const { return m_screen; }
    /// A terminal that shows wide characters in one cell.
    void showWideNarrow() { m_wideIsNarrow = true; }

private:
    void put(char32_t c) {
        if (!m_synchronized) ADD_FAILURE() << "drawn outside the synchronized update";
        if (m_cursorShown) ADD_FAILURE() << "drawn with the cursor shown";
        if (m_autowrap) ADD_FAILURE() << "drawn with autowrap on";
        const bool wide = isWide(c) && !m_wideIsNarrow;
        split(m_x);
        if (wide) split(m_x + 1);
        m_screen.at(m_x, m_y) = {c, m_pen.fg, m_pen.bg, m_pen.bold};
        if (wide) m_screen.at(m_x + 1, m_y) = {0, m_pen.fg, m_pen.bg, m_pen.bold};
        m_x = std::min(m_x + (wide ? 2 : 1), m_screen.columns() - 1);
    }
    /// Writing over half of a wide character blanks the other half.
    void split(int x) {
        if (m_screen.at(x, m_y).ch == 0 && x > 0) m_screen.at(x - 1, m_y).ch = U' ';
        if (x + 1 < m_screen.columns() && m_screen.at(x + 1, m_y).ch == 0) m_screen.at(x + 1, m_y).ch = U' ';
    }

    void control(const std::string& text, char final) {
        if (text.starts_with('?')) {
            const bool on = final == 'h';
            ASSERT_TRUE(on || final == 'l');
            if (text == "?2026")
                m_synchronized = on;
            else if (text == "?25")
                m_cursorShown = on;
            else if (text == "?7")
                m_autowrap = on;
            else
                FAIL() << text;
            return;
        }
        std::vector<int> p;
        for (const auto part : std::views::split(text, ';')) {
            p.push_back(0);
            std::from_chars(part.data(), part.data() + part.size(), p.back());
        }
        if (final == 'H') {
            p.resize(2);
            m_y = std::max(1, p[0]) - 1;
            m_x = std::max(1, p[1]) - 1;
            ASSERT_TRUE(m_screen.contains(m_x, m_y));
        } else if (final == 'J') {
            ASSERT_EQ(text, "2");
            for (int y = 0; y < m_screen.rows(); ++y)
                for (int x = 0; x < m_screen.columns(); ++x)
                    m_screen.at(x, y) = m_pen;
        } else if (final == 'm') {
            style(p);
        } else {
            FAIL() << "unknown sequence " << text << final;
        }
    }
    void style(const std::vector<int>& p) {
        const auto color = [&](std::size_t i) {
            const auto part = [&](std::size_t k) { return static_cast<std::uint8_t>(p.at(i + k)); };
            return Rgb{part(2), part(3), part(4)};
        };
        for (std::size_t i = 0; i < p.size(); ++i) {
            switch (p[i]) {
            case 0: m_pen = Cell{}; break;
            case 1: m_pen.bold = true; break;
            case 22: m_pen.bold = false; break;
            case 38: m_pen.fg = color(i), i += 4; break;
            case 48: m_pen.bg = color(i), i += 4; break;
            default: FAIL() << "unknown style " << p[i];
            }
        }
    }

    Grid m_screen;
    Cell m_pen{U' ', {9, 9, 9}, {8, 8, 8}, true};
    int m_x = 0, m_y = 0;
    bool m_autowrap = true, m_cursorShown = true, m_synchronized = false, m_wideIsNarrow = false;
};

Grid gridOf(std::initializer_list<std::u32string_view> lines) {
    Grid grid{static_cast<int>(lines.begin()->size()), static_cast<int>(lines.size())};
    int y = 0;
    for (const std::u32string_view line : lines) {
        for (int x = 0; x < grid.columns(); ++x)
            grid.at(x, y).ch = line[static_cast<std::size_t>(x)];
        ++y;
    }
    return grid;
}

/// Changes some random cells, keeping wide characters whole.
void scribble(Grid& grid, std::mt19937& random, int count) {
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random()) % n; };
    const auto clearHalves = [&](int x, int y) {
        if (grid.at(x, y).ch == 0) grid.at(x - 1, y).ch = U'.';
        if (x + 1 < grid.columns() && grid.at(x + 1, y).ch == 0) grid.at(x + 1, y).ch = U'.';
    };
    const std::u32string_view characters = U"ab  ─é漢字\U0001F600";
    const std::array<Rgb, 3> colors{{{0, 0, 0}, {255, 255, 255}, {10, 200, 30}}};
    const auto place = [&] {
        return std::pair{static_cast<int>(below(static_cast<std::size_t>(grid.columns()))),
                         static_cast<int>(below(static_cast<std::size_t>(grid.rows())))};
    };
    for (int i = 0; i < count; ++i) {
        const auto [x, y] = place();
        Cell cell{characters[below(characters.size())], colors[below(3)], colors[below(3)], below(2) == 0};
        const bool wide = isWide(cell.ch);
        if (wide && x + 1 >= grid.columns()) continue;
        clearHalves(x, y);
        if (wide) clearHalves(x + 1, y);
        grid.at(x, y) = cell;
        if (!wide) continue;
        cell.ch = 0;
        grid.at(x + 1, y) = cell;
    }
    grid.cursor.reset();
    if (below(2) == 0) grid.cursor = place();
}

TEST(EncodeFrame, RandomFramesArriveAsDrawn) {
    std::mt19937 random{7};
    for (int round = 0; round < 60; ++round) {
        const int columns = 1 + static_cast<int>(random() % 24), rows = 1 + static_cast<int>(random() % 8);
        FakeTerminal screen{columns, rows};
        std::optional<Grid> shown;
        Grid next{columns, rows};
        for (int frame = 0; frame < 30; ++frame) {
            scribble(next, random, static_cast<int>(random() % 12));
            screen.write(encodeFrame(shown, next));
            ASSERT_EQ(screen.difference(next), "") << "round " << round << ", frame " << frame;
            ASSERT_EQ(encodeFrame(next, next), "");
            shown = next;
        }
    }
}

TEST(EncodeFrame, AnotherSizeSendsAll) {
    const Grid old = gridOf({U"abc", U"def"});
    const Grid next = gridOf({U"abcd"});
    EXPECT_EQ(encodeFrame(old, next), encodeFrame(std::nullopt, next));
    EXPECT_NE(encodeFrame(old, next).find("\x1b[2J"), std::string::npos);
}

TEST(EncodeFrame, SendsWhatChangedOnly) {
    const Grid old = gridOf({U"hello", U"world"});
    Grid next = old;
    next.at(1, 1).ch = U'0';
    next.at(2, 1).ch = U'R';
    EXPECT_EQ(encodeFrame(old, next), "\x1b[?2026h\x1b[2;2H\x1b[0;38;2;255;255;255;48;2;0;0;0m0R\x1b[?2026l");
    Grid bold = old;
    bold.at(1, 0).bold = true;
    for (int x = 0; x < 3; ++x)
        bold.at(x, 0).fg = {1, 2, 3};
    EXPECT_EQ(encodeFrame(old, bold), "\x1b[?2026h\x1b[H\x1b[0;38;2;1;2;3;48;2;0;0;0mh\x1b[1me\x1b[22ml\x1b[?2026l");
}

TEST(EncodeFrame, CursorAlone) {
    Grid old = gridOf({U"ab", U"cd"});
    Grid next = old;
    next.cursor = {1, 1};
    EXPECT_EQ(encodeFrame(old, next), "\x1b[?2026h\x1b[2;2H\x1b[?25h\x1b[?2026l");
    old.cursor = {0, 1};
    EXPECT_EQ(encodeFrame(old, next), "\x1b[?2026h\x1b[2;2H\x1b[?2026l");
    next.cursor.reset();
    EXPECT_EQ(encodeFrame(old, next), "\x1b[?2026h\x1b[?25l\x1b[?2026l");
    next.cursor = {5, 5}; // outside: hidden
    EXPECT_EQ(encodeFrame(old, next), "\x1b[?2026h\x1b[?25l\x1b[?2026l");
}

TEST(EncodeFrame, HalvesAndControlCharacters) {
    // The halves of a wide character change together.
    Grid old{3, 1};
    old.at(0, 0).ch = U'漢';
    old.at(1, 0).ch = 0;
    Grid next = old;
    next.at(1, 0).bg = {1, 1, 1};
    EXPECT_NE(encodeFrame(old, next).find("漢"), std::string::npos);

    // Controls and a half without its character are spaces.
    Grid odd{4, 1};
    odd.at(0, 0).ch = 0;
    odd.at(1, 0).ch = 0x1B;
    odd.at(2, 0).ch = 0;
    odd.at(3, 0).ch = 0x9B;
    FakeTerminal screen{4, 1};
    screen.write(encodeFrame(std::nullopt, odd));
    EXPECT_EQ(screen.difference(Grid{4, 1}), "");
}

TEST(EncodeFrame, InTheColorsTheTerminalHas) {
    Grid grid{2, 1};
    grid.at(0, 0) = {U'a', {250, 10, 10}, {0, 0, 0}, false};
    grid.at(1, 0) = {U'b', {30, 30, 30}, {20, 20, 20}, false}; // two grays that fewer colors make one: white on it
    const auto shown = [&](ColorDepth depth) { return encodeFrame(Grid{2, 1}, grid, depth); };
    EXPECT_EQ(shown(ColorDepth::TrueColor),
              "\x1b[?2026h\x1b[H\x1b[0;38;2;250;10;10;48;2;0;0;0ma\x1b[38;2;30;30;30;48;2;20;20;20mb\x1b[?2026l");
    EXPECT_EQ(shown(ColorDepth::Basic), "\x1b[?2026h\x1b[H\x1b[0;91;40ma\x1b[97;40mb\x1b[?2026l");
}

TEST(Colors, TheNearestOfThoseThereAre) {
    EXPECT_EQ(nearestColor({0, 0, 0}, ColorDepth::Basic), 0);
    EXPECT_EQ(nearestColor({255, 255, 255}, ColorDepth::Basic), 15);
    EXPECT_EQ(nearestColor({120, 130, 125}, ColorDepth::Basic), 8);
    EXPECT_EQ(nearestColor({95, 135, 175}, ColorDepth::Indexed), 67); // in the cube
    EXPECT_EQ(nearestColor({28, 28, 28}, ColorDepth::Indexed), 234);  // a gray
    EXPECT_EQ(nearestColor({255, 255, 255}, ColorDepth::Indexed), 231);
    // A gray of the list and a color of the cube are themselves.
    for (int i = 0; i < 24; ++i) {
        const auto v = static_cast<std::uint8_t>(8 + 10 * i);
        EXPECT_EQ(nearestColor({v, v, v}, ColorDepth::Indexed), 232 + i);
    }
    EXPECT_EQ(foregroundCode({1, 2, 3}, ColorDepth::TrueColor), "38;2;1;2;3");
    EXPECT_EQ(backgroundCode({28, 28, 28}, ColorDepth::Indexed), "48;5;234");
    EXPECT_EQ(backgroundCode({255, 0, 0}, ColorDepth::Basic), "101");
}

TEST(Colors, TheEnvironmentSaysHowMany) {
    using Variables = std::map<std::string, std::string>;
    const auto depth = [](Variables set) {
        return colorDepth([&](const char* name) { return set.contains(name) ? set[name] : std::string{}; });
    };
    EXPECT_EQ(depth({{"COLORTERM", "truecolor"}, {"TERM", "xterm-256color"}}), ColorDepth::TrueColor);
    EXPECT_EQ(depth({{"TERM", "xterm-256color"}}), ColorDepth::Indexed);
    EXPECT_EQ(depth({{"TERM", "xterm-kitty"}}), ColorDepth::TrueColor);
    EXPECT_EQ(depth({{"TERM", "xterm-256color"}, {"TERM_PROGRAM", "Apple_Terminal"}}), ColorDepth::Indexed);
    EXPECT_EQ(depth({{"COLORTERM", "truecolor"}, {"IMLUI_TERMINAL_COLORS", "16"}}), ColorDepth::Basic);
    EXPECT_EQ(depth({{"TERM", "linux"}, {"IMLUI_TERMINAL_COLORS", "true"}}), ColorDepth::TrueColor);
#if defined(_WIN32)
    EXPECT_EQ(depth({}), ColorDepth::TrueColor); // its console says nothing
#else
    EXPECT_EQ(depth({{"TERM", "linux"}}), ColorDepth::Basic);
#endif
}

TEST(EncodeFrame, TheRowStaysInPlaceWhenTheTerminalShowsAWideCharacterNarrow) {
    Grid next{4, 1};
    next.at(0, 0).ch = U'漢';
    next.at(1, 0).ch = 0;
    next.at(2, 0).ch = U'|';
    FakeTerminal screen{4, 1};
    screen.showWideNarrow();
    screen.write(encodeFrame(std::nullopt, next));
    EXPECT_EQ(static_cast<std::uint32_t>(screen.screen().at(2, 0).ch), static_cast<std::uint32_t>(U'|'));
}

// ------------------------------------------------------------------ the parser

constexpr Mods ctrl{.ctrl = true}, shift{.shift = true}, alt{.alt = true};

KeyEvent key(ImGuiKey k, Mods mods = {}) { return {k, mods}; }
KeyEvent letter(char c, Mods mods = {}) {
    return {static_cast<ImGuiKey>(static_cast<int>(ImGuiKey::ImGuiKey_A) + c - 'A'), mods};
}
Event text(std::string s) { return TextEvent{std::move(s)}; }
MouseEvent mouse(MouseKind kind, int column, int row, int button = 0, Mods mods = {}) {
    return {kind, column, row, button, 0, 0, mods};
}
MouseEvent wheel(int column, int row, float x, float y, Mods mods = {}) {
    return {MouseKind::Wheel, column, row, 0, x, y, mods};
}

std::string describe(const Mods& mods) {
    return std::format("{}{}{}", mods.ctrl ? "ctrl " : "", mods.shift ? "shift " : "", mods.alt ? "alt " : "");
}
std::string describe(const std::vector<Event>& events) {
    std::string out;
    for (const Event& e : events) {
        if (const auto* k = std::get_if<KeyEvent>(&e))
            out += std::format("key {} {}\n", static_cast<int>(k->key), describe(k->mods));
        else if (const auto* t = std::get_if<TextEvent>(&e))
            out += std::format("text '{}'\n", t->text);
        else if (const auto* m = std::get_if<MouseEvent>(&e))
            out += std::format("mouse {} {},{} button {} wheel {},{} {}\n", static_cast<int>(m->kind), m->column,
                               m->row, m->button, m->wheelX, m->wheelY, describe(m->mods));
    }
    return out;
}

void expectEvents(std::string_view bytes, const std::vector<Event>& expected) {
    InputParser parser;
    EXPECT_EQ(describe(parser.feed(bytes)), describe(expected)) << testing::PrintToString(bytes);
    EXPECT_FALSE(parser.pending()) << testing::PrintToString(bytes);
}

TEST(InputParser, TextAndControlKeys) {
    expectEvents("hé漢\U0001F600", {text("hé漢\U0001F600")});
    expectEvents("\x01", {letter('A', ctrl)});
    expectEvents("\x11\x1a", {letter('Q', ctrl), letter('Z', ctrl)});
    expectEvents("a\rb", {text("a"), key(ImGuiKey::ImGuiKey_Enter), text("b")});
    expectEvents("\t\x1b[Z", {key(ImGuiKey::ImGuiKey_Tab), key(ImGuiKey::ImGuiKey_Tab, shift)});
    expectEvents("\x7f\x08", {key(ImGuiKey::ImGuiKey_Backspace), key(ImGuiKey::ImGuiKey_Backspace)});
    expectEvents(std::string_view{"\0", 1}, {key(ImGuiKey::ImGuiKey_Space, ctrl)});
    // Bytes that are no character.
    expectEvents("a\xff\xc3(\xed\xa0\x80z", {text("a\uFFFD\uFFFD(\uFFFD\uFFFD\uFFFDz")});
}

TEST(InputParser, KeysWithModifiers) {
    expectEvents("\x1b[A\x1b[B\x1b[C\x1b[D", {key(ImGuiKey::ImGuiKey_UpArrow), key(ImGuiKey::ImGuiKey_DownArrow),
                                              key(ImGuiKey::ImGuiKey_RightArrow), key(ImGuiKey::ImGuiKey_LeftArrow)});
    expectEvents("\x1bOA\x1bOH\x1bOF\x1bOP\x1bOS",
                 {key(ImGuiKey::ImGuiKey_UpArrow), key(ImGuiKey::ImGuiKey_Home), key(ImGuiKey::ImGuiKey_End),
                  key(ImGuiKey::ImGuiKey_F1), key(ImGuiKey::ImGuiKey_F4)});
    expectEvents("\x1b[1;5C\x1b[1;2H\x1b[1;3F\x1b[3;8~",
                 {key(ImGuiKey::ImGuiKey_RightArrow, ctrl), key(ImGuiKey::ImGuiKey_Home, shift),
                  key(ImGuiKey::ImGuiKey_End, alt), key(ImGuiKey::ImGuiKey_Delete, {true, true, true})});
    expectEvents("\x1b[2~\x1b[5~\x1b[6~\x1b[1~\x1b[4~",
                 {key(ImGuiKey::ImGuiKey_Insert), key(ImGuiKey::ImGuiKey_PageUp), key(ImGuiKey::ImGuiKey_PageDown),
                  key(ImGuiKey::ImGuiKey_Home), key(ImGuiKey::ImGuiKey_End)});
    expectEvents("\x1b[11~\x1b[15~\x1b[17~\x1b[21~\x1b[23~\x1b[24;5~\x1b[1;2Q\x1bO5R\x1b[[E",
                 {key(ImGuiKey::ImGuiKey_F1), key(ImGuiKey::ImGuiKey_F5), key(ImGuiKey::ImGuiKey_F6),
                  key(ImGuiKey::ImGuiKey_F10), key(ImGuiKey::ImGuiKey_F11), key(ImGuiKey::ImGuiKey_F12, ctrl),
                  key(ImGuiKey::ImGuiKey_F2, shift), key(ImGuiKey::ImGuiKey_F3, ctrl), key(ImGuiKey::ImGuiKey_F5)});
    expectEvents("\x1bx\x1bX\x1b\x01\x1b\r\x1b/",
                 {letter('X', alt), letter('X', {.shift = true, .alt = true}), letter('A', {.ctrl = true, .alt = true}),
                  key(ImGuiKey::ImGuiKey_Enter, alt), key(ImGuiKey::ImGuiKey_Slash, alt)});
}

TEST(InputParser, Mouse) {
    expectEvents("\x1b[<0;1;1M\x1b[<0;10;5m", {mouse(MouseKind::Press, 0, 0), mouse(MouseKind::Release, 9, 4)});
    expectEvents("\x1b[<1;2;2M\x1b[<2;2;2M", {mouse(MouseKind::Press, 1, 1, 2), mouse(MouseKind::Press, 1, 1, 1)});
    expectEvents("\x1b[<35;300;120M\x1b[<32;3;3M", {mouse(MouseKind::Move, 299, 119), mouse(MouseKind::Move, 2, 2)});
    expectEvents("\x1b[<64;1;1M\x1b[<65;1;1M\x1b[<66;1;1M\x1b[<67;1;1M",
                 {wheel(0, 0, 0, 1), wheel(0, 0, 0, -1), wheel(0, 0, 1, 0), wheel(0, 0, -1, 0)});
    expectEvents(
        "\x1b[<16;1;1M\x1b[<4;1;1M\x1b[<72;1;1M",
        {mouse(MouseKind::Press, 0, 0, 0, ctrl), mouse(MouseKind::Press, 0, 0, 0, shift), wheel(0, 0, 0, 1, alt)});
    // Malformed reports, and the old form, whose three bytes aren't text.
    expectEvents("\x1b[<0;1Mx\x1b[<0;;1M\x1b[<99999999999;1;1M\x1b[M !!y", {text("xy")});
}

TEST(InputParser, EscapeKey) {
    InputParser parser;
    EXPECT_TRUE(parser.feed("\x1b").empty());
    EXPECT_TRUE(parser.pending());
    EXPECT_EQ(describe(parser.flush()), describe({key(ImGuiKey::ImGuiKey_Escape)}));
    EXPECT_FALSE(parser.pending());
    EXPECT_TRUE(parser.flush().empty());
    // The mouse moved right after it.
    expectEvents("\x1b\x1b[<35;1;1M", {key(ImGuiKey::ImGuiKey_Escape), mouse(MouseKind::Move, 0, 0)});
}

TEST(InputParser, Paste) {
    expectEvents("\x1b[200~one\r\ntwo\rthree\n\tfour\x1b[201~", {text("one\ntwo\nthree\n\tfour")});
    expectEvents("a\x1b[200~\x1b[A\x03\x1b[201~b", {text("a"), text("[A"), text("b")});
    expectEvents("\x1b[200~\x1b[201~", {});
    // Across feeds, and flushes between them don't end it.
    InputParser parser;
    EXPECT_TRUE(parser.feed("\x1b[200~first ").empty());
    EXPECT_TRUE(parser.flush().empty());
    EXPECT_TRUE(parser.feed("second\x1b[20").empty());
    EXPECT_TRUE(parser.flush().empty());
    EXPECT_EQ(describe(parser.feed("1~x")), describe({text("first second"), text("x")}));
    // A lost end: given up at last, so the keys work again.
    EXPECT_TRUE(parser.feed("\x1b[200~lost").empty());
    std::vector<Event> events;
    for (int i = 0; i < 1000 && events.empty(); ++i)
        events = parser.flush();
    EXPECT_EQ(describe(events), describe({text("lost")}));
    EXPECT_EQ(describe(parser.feed("\x03")), describe({letter('C', ctrl)}));
}

TEST(InputParser, AHugePasteComesInWholeCharacters) {
    InputParser parser;
    std::string sent, got;
    for (int i = 0; i < 900'000; ++i)
        sent += "漢";
    std::size_t parts = 0;
    const std::string bytes = "\x1b[200~" + sent + "\x1b[201~";
    for (std::size_t i = 0; i < bytes.size(); i += 65'537) {
        for (const Event& e : parser.feed(std::string_view{bytes}.substr(i, 65'537))) {
            const std::string& part = std::get<TextEvent>(e).text;
            EXPECT_EQ(part.size() % 3, 0u);
            got += part;
            ++parts;
        }
    }
    EXPECT_TRUE(got == sent);
    EXPECT_GT(parts, 1u);
    EXPECT_FALSE(parser.pending());
}

TEST(Title, HasNoControlCharacters) {
    using imlui::terminal::titleText;
    EXPECT_EQ(titleText("repo \xe2\x80\x94 main"), "repo \xe2\x80\x94 main");
    EXPECT_EQ(titleText("a\x1b]2;x\x07" "b\x7f" "c\n"), "a]2;xbc");
    // U+009B, U+009C and U+009D: a sequence's start and end for a terminal that reads them so.
    EXPECT_EQ(titleText("a\xc2\x9b" "31mb\xc2\x9c\xc2\x9d" "c\xc2\x80"), "a31mbc");
    EXPECT_EQ(titleText("caf\xc3\xa9 \xc2\xa0\xc2"), "caf\xc3\xa9 \xc2\xa0\xc2"); // é, a no-break space, a cut one
}

// A frame sets the window's title: the terminal is sent it once, again when it changed (back to an earlier one too),
// and again after it was opened anew.
TEST(Title, IsSentWhenItChanged) {
    imlui::terminal::SentTitle sent;
    EXPECT_EQ(sent.sequenceFor("Files"), "\x1b]2;Files\x07");
    for (int frame = 0; frame < 100; ++frame)
        EXPECT_EQ(sent.sequenceFor("Files"), "");
    EXPECT_EQ(sent.sequenceFor("Files \xe2\x80\x94 notes.txt"), "\x1b]2;Files \xe2\x80\x94 notes.txt\x07");
    EXPECT_EQ(sent.sequenceFor("Files \xe2\x80\x94 notes.txt"), "");
    EXPECT_EQ(sent.sequenceFor("Files"), "\x1b]2;Files\x07");
    EXPECT_EQ(sent.sequenceFor(""), "\x1b]2;\x07"); // no title is one too
    EXPECT_EQ(sent.sequenceFor(""), "");
    EXPECT_EQ(sent.sequenceFor("a\x1b]2;x\x07" "b"), "\x1b]2;a]2;xb\x07"); // without its control characters
    EXPECT_EQ(sent.sequenceFor("a\x1b]2;x\x07" "b"), "");
    sent.forget();
    EXPECT_EQ(sent.sequenceFor("a\x1b]2;x\x07" "b"), "\x1b]2;a]2;xb\x07");
}

TEST(InputParser, SkipsWhatItDoesNotKnow) {
    expectEvents("a\x1b[?62;1;6cb\x1b[Ic\x1b[>0;276;0cd", {text("abcd")});
    expectEvents("\x1b]11;rgb:0000/0000/0000\x1b\\x\x1b]0;title\ay\x1bP1$r0m\x1b\\z", {text("xyz")});
    expectEvents("\x1b[1;2;3;4;5xa\x1b[ qb\x1b[999~c", {text("abc")});
    expectEvents("\x1b[99999999999999999999~a\x1b[1;99999999999999A", {text("a"), key(ImGuiKey::ImGuiKey_UpArrow)});
    // Cut by something else.
    expectEvents("\x1b[12\x1b[Aa", {key(ImGuiKey::ImGuiKey_UpArrow), text("a")});
    expectEvents("\x1b[12\ra", {key(ImGuiKey::ImGuiKey_Enter), text("a")});
}

TEST(InputParser, EndlessSequencesAreSkippedToo) {
    for (const std::string_view start : {"\x1b[", "\x1b[<", "\x1b]"}) {
        InputParser parser;
        EXPECT_TRUE(parser.feed(start).empty());
        for (int i = 0; i < 200; ++i)
            EXPECT_TRUE(parser.feed(std::string(5000, '1')).empty());
        const std::vector<Event> events = parser.feed(start == "\x1b]" ? "\x1b\\end" : "~end");
        EXPECT_EQ(describe(events), describe({text("end")}));
    }
    // One whose rest never comes is given up.
    InputParser parser;
    EXPECT_TRUE(parser.feed("\x1b[1;").empty());
    for (int i = 0; i < 100 && parser.pending(); ++i)
        EXPECT_TRUE(parser.flush().empty());
    EXPECT_FALSE(parser.pending());
    // Alt+[ is the start of one.
    EXPECT_TRUE(parser.feed("\x1b[").empty());
    std::vector<Event> events;
    for (int i = 0; i < 100 && events.empty(); ++i)
        events = parser.flush();
    EXPECT_EQ(describe(events), describe({key(ImGuiKey::ImGuiKey_LeftBracket, alt)}));
}

/// Joins texts that follow each other: typed text is cut where a feed ends.
std::vector<Event> joined(const std::vector<Event>& events) {
    std::vector<Event> out;
    for (const Event& e : events) {
        const auto* t = std::get_if<TextEvent>(&e);
        auto* last = out.empty() ? nullptr : std::get_if<TextEvent>(&out.back());
        if (t && last)
            last->text += t->text;
        else
            out.push_back(e);
    }
    return out;
}

TEST(InputParser, EverySplitPoint) {
    const std::array<std::string, 4> streams{
        "hé漢\U0001F600!\x1b[1;5C\x1bOP\x1b[24~\x7f\x1b[Zz",
        "\x1b[<0;12;5M\x1b[<0;12;5m\x1b[<35;13;5M\x1b[<65;1;1M\x1bx\x01q\x1b[M !!r",
        "a\x1b[200~pé\r\nq\x1b[31m\x1b[201~b\x1b[A\x1b[[A\x1bO5P",
        "\x1b]11;rgb:1/2/3\x1b\\x\x1b[?1;2cy\x1bP1\x1b\\\xff\xe6\xbcw\x1b\x1b[Bk",
    };
    for (const std::string& stream : streams) {
        InputParser whole;
        const std::string expected = describe(joined(whole.feed(stream)));
        for (std::size_t i = 0; i <= stream.size(); ++i) {
            InputParser parser;
            std::vector<Event> events = parser.feed(std::string_view{stream}.substr(0, i));
            events.append_range(parser.feed(std::string_view{stream}.substr(i)));
            EXPECT_EQ(describe(joined(events)), expected) << "split at " << i;
            EXPECT_FALSE(parser.pending());
        }
        InputParser parser;
        std::vector<Event> events;
        for (const char& c : stream)
            events.append_range(parser.feed({&c, 1}));
        EXPECT_EQ(describe(joined(events)), expected) << "byte by byte";
    }
}

TEST(InputParser, RandomBytesNeverStick) {
    std::mt19937 random{3};
    const std::string_view likely = "\x1b\x1b\x1b[[<;;0123456789MmOP~]\\\x07 \x18";
    InputParser parser;
    for (int i = 0; i < 20'000; ++i) {
        std::string bytes;
        for (auto n = random() % 9; n > 0; --n)
            bytes += random() % 4 == 0 ? static_cast<char>(random() % 256) : likely[random() % likely.size()];
        for (const Event& e : parser.feed(bytes)) {
            if (const auto* k = std::get_if<KeyEvent>(&e)) EXPECT_NE(k->key, ImGuiKey::ImGuiKey_None);
            if (const auto* t = std::get_if<TextEvent>(&e)) EXPECT_FALSE(t->text.empty());
        }
    }
    for (int i = 0; i < 1000 && parser.pending(); ++i)
        static_cast<void>(parser.flush());
    EXPECT_FALSE(parser.pending());
}

TEST(TimedInput, AnEscIsTheEscapeKeyOnlyAfterAQuietMoment) {
    using namespace std::chrono_literals;
    const TimedInput::Time start{1h};
    const std::string escapeKey = describe({key(ImGuiKey::ImGuiKey_Escape)});

    // A mouse report cut after its first byte. Asked again at once, as while ImGui has events left: not a key yet.
    TimedInput input;
    EXPECT_EQ(input.patience(start), std::chrono::milliseconds::max());
    EXPECT_TRUE(input.take("\x1b", start).empty());
    EXPECT_EQ(input.patience(start), 20ms);
    for (int i = 0; i < 100; ++i)
        EXPECT_TRUE(input.take("", start + 5ms).empty());
    EXPECT_EQ(input.patience(start + 5ms), 15ms);
    EXPECT_EQ(describe(input.take("[<35;1;1M", start + 19ms)), describe({mouse(MouseKind::Move, 0, 0)}));
    EXPECT_EQ(input.patience(start + 19ms), std::chrono::milliseconds::max());

    // The key: as soon as the moment is over.
    EXPECT_TRUE(input.take("\x1b", start + 1s).empty());
    EXPECT_TRUE(input.take("", start + 1s + 19ms).empty());
    EXPECT_EQ(input.patience(start + 1s + 20ms), 0ms);
    EXPECT_EQ(describe(input.take("", start + 1s + 20ms)), escapeKey);

    // The end of a paste takes many moments, not many calls.
    EXPECT_TRUE(input.take("\x1b[200~text", start + 2s).empty());
    for (int i = 0; i < 1000; ++i)
        EXPECT_TRUE(input.take("", start + 2s + 25ms).empty());
    EXPECT_EQ(input.patience(start + 2s + 25ms), 20ms);
}

// ------------------------------------------------------------------ the events in ImGui

class SendToImGui : public testing::Test {
protected:
    SendToImGui()
        : m_frame{options([this] {
              if (m_inFrame) m_inFrame();
          })} {
        EXPECT_EQ(m_frame.run(R"(
            s = state { name = "", ticked = false, clicks = 0 }
            root = Column {
                TextField { id = "name", label = "Name", text = bind(s, "name"), width = 320 },
                Checkbox { id = "tick", text = "Tick", checked = bind(s, "ticked") },
                Button { id = "go", text = "Go", onClicked = function() s.clicks = s.clicks + 1 end },
            }
            function expect(what, value)
                if value ~= what then error(("expected %s, got %s"):format(tostring(what), tostring(value))) end
            end
        )"),
                  "");
        settle();
    }
    static imlui::testing::HeadlessFrame::Options options(std::function<void()> afterTree) {
        imlui::testing::HeadlessFrame::Options o;
        o.builtins = true;
        o.afterTree = std::move(afterTree);
        return o;
    }

    void send(std::string_view bytes) {
        m_now += pause;
        m_events.add(m_parser.feed(bytes), m_now);
    }
    /// Draws until ImGui worked the queue off. Returns the keys it saw pressed, with the modifiers of that frame.
    std::string settle() {
        auto keys = std::views::iota(static_cast<int>(ImGuiKey::ImGuiKey_NamedKey_BEGIN),
                                     static_cast<int>(ImGuiKey::ImGuiKey_GamepadStart)) |
                    std::views::filter([](int k) {
                        return k < static_cast<int>(ImGuiKey::ImGuiKey_LeftCtrl) ||
                               k > static_cast<int>(ImGuiKey::ImGuiKey_RightSuper);
                    }) |
                    std::views::transform([](int k) { return static_cast<ImGuiKey>(k); });
        std::string seen;
        for (int i = 0, after = 0; i < 200 && after < 3; ++i) {
            m_events.send();
            m_frame.renderFrame("root");
            if (!m_events.waiting()) ++after;
            const ImGuiIO& io = ImGui::GetIO();
            for (const ImGuiKey k : keys)
                if (ImGui::IsKeyPressed(k, false))
                    seen += describe(Mods{io.KeyCtrl, io.KeyShift, io.KeyAlt}) + ImGui::GetKeyName(k) + "; ";
        }
        EXPECT_FALSE(inputQueued());
        for (const ImGuiKey k : keys)
            EXPECT_FALSE(ImGui::IsKeyDown(k)) << ImGui::GetKeyName(k) << " is still down";
        return seen;
    }
    void clickField() {
        send("\x1b[<0;10;2M\x1b[<0;10;2m");
        settle();
    }

    std::function<void()> m_inFrame; ///< called inside every frame
    imlui::testing::HeadlessFrame m_frame;
    InputParser m_parser;
    EventQueue m_events;
    EventQueue::Time m_now;
    std::chrono::milliseconds pause{100}; ///< before each send()
};

TEST_F(SendToImGui, KeysArePressedOnceWithTheirModifiers) {
    send("\x01");
    EXPECT_EQ(settle(), "ctrl A; ");
    send("\x1b[Z");
    EXPECT_EQ(settle(), "shift Tab; ");
    // A burst: every press counts, each with its own modifiers.
    send("\x1b[B\x1b[B\x1b[1;5C\x01\x01\x1b[24~");
    EXPECT_EQ(settle(), "DownArrow; DownArrow; ctrl RightArrow; ctrl A; ctrl A; F12; ");
    send("n");
    EXPECT_EQ(settle(), "N; ");
    send("N");
    EXPECT_EQ(settle(), "shift N; ");
    // A US keyboard's, whatever typed them.
    send("?");
    EXPECT_EQ(settle(), "shift Slash; ");
    send("+");
    EXPECT_EQ(settle(), "shift Equal; ");
    send("\"");
    EXPECT_EQ(settle(), "shift Apostrophe; ");
}

TEST_F(SendToImGui, ClickTypeAndEdit) {
    clickField();
    send("hello");
    settle();
    EXPECT_EQ(m_frame.run("expect('hello', s.name)"), "");
    // Characters on their own, queued faster than the frames.
    send("W");
    send("o");
    send("o");
    send(" ");
    send("é");
    settle();
    EXPECT_EQ(m_frame.run("expect('helloWoo é', s.name)"), "");
    send("\x7f\x7f\x1b[D\x1b[3~!");
    settle();
    EXPECT_EQ(m_frame.run("expect('helloWo!', s.name)"), "");
    send("\x01new"); // select all, and type over it
    settle();
    EXPECT_EQ(m_frame.run("expect('new', s.name)"), "");
    send("\x1b[200~ pasted\x1b[201~");
    settle();
    EXPECT_EQ(m_frame.run("expect('new pasted', s.name)"), "");
}

// What one read brings: each character is a key, in turn.
TEST_F(SendToImGui, ABurstIsTypedKeyByKey) {
    ASSERT_EQ(m_frame.run(R"(
        keys = ""
        root = Column { root,
            Shortcut { "J", onActivated = function() keys = keys .. "j" end },
            Shortcut { "Shift+G", onActivated = function() keys = keys .. "G" end },
            Shortcut { "Enter", onActivated = function() keys = keys .. "!" end },
            Shortcut { "Slash", onActivated = function() ui.ids.name:focus() end },
        }
    )"),
              "");
    settle(); // a shortcut works from the next frame on
    send("jj");
    EXPECT_EQ(settle(), "J; J; ");
    send("jGj\rj");
    settle();
    EXPECT_EQ(m_frame.run("expect('jjjGj!j', keys)"), "");
    // A shortcut moves the focus: what follows is typed there, and not a character twice or lost.
    send("j/cjÃ© x");
    settle();
    EXPECT_EQ(m_frame.run("expect('jjjGj!jj', keys); expect('cjÃ© x', s.name)"), "");
    send("jjæ¼¢"
         "??\x7fJJ");
    settle();
    EXPECT_EQ(m_frame.run("expect('cjÃ© xjjæ¼¢?JJ', s.name); expect('jjjGj!jj', keys)"), "");
}

// Shortcut elements take the terminal's keys (`?` is Shift+Slash), only the top layer's, and not a plain key typed into
// a field.
TEST_F(SendToImGui, ShortcutElementsTakeTheKeys) {
    ASSERT_EQ(m_frame.run(R"(
        keys = ""
        d = state { open = false }
        root = Column {
            TextField { label = "Name", text = bind(s, "name"), width = 320 },
            Shortcut { "J", onActivated = function() keys = keys .. "j" end },
            Shortcut { "Shift+Slash", onActivated = function() d.open = true end },
            Dialog { title = "Help", open = bind(d, "open"),
                     Shortcut { "J", onActivated = function() keys = keys .. "J" end } },
        }
    )"),
              "");
    settle();
    send("jj");
    settle();
    EXPECT_EQ(m_frame.run("expect('jj', keys)"), "");
    send("?");
    settle();
    EXPECT_EQ(m_frame.run("expect(true, d.open)"), "");
    send("j");
    settle();
    EXPECT_EQ(m_frame.run("expect('jjJ', keys)"), ""); // the dialog's, not the window's
    ASSERT_EQ(m_frame.run("d.open = false"), "");
    settle();
    clickField();
    send("j");
    settle();
    EXPECT_EQ(m_frame.run("expect('jjJ', keys); expect('j', s.name)"), "");
}

// A terminal sends a held key as presses one after the other: a Shortcut without `repeats` can't tell, and one with it
// fires once for each as well.
TEST_F(SendToImGui, AHeldKeyIsPressesToAShortcut) {
    ASSERT_EQ(m_frame.run(R"(once, again = 0, 0
        root = Column { root, Shortcut { "J", onActivated = function() once = once + 1 end },
                        Shortcut { "K", repeats = true, onActivated = function() again = again + 1 end } })"),
              "");
    settle();
    for (int i = 0; i < 4; ++i) {
        send("j");
        settle();
        send("k");
        settle();
    }
    EXPECT_EQ(m_frame.run("expect(4, once); expect(4, again)"), "");
}

TEST_F(SendToImGui, APasteIsNoKeys) {
    ASSERT_EQ(m_frame.run(R"(keys = 0
        root = Column { root, Shortcut { "J", onActivated = function() keys = keys + 1 end } })"),
              "");
    send("\x1b[200~j\x1b[201~\x1b[200~jjj\x1b[201~");
    EXPECT_EQ(settle(), "");
    // Without the brackets: more at once than anyone types.
    send(std::string(EventQueue::maxTyped + 1, 'j'));
    EXPECT_EQ(settle(), "");
    // Its end in a read of its own, and short lines.
    pause = std::chrono::milliseconds{1};
    send("jj");
    EXPECT_EQ(settle(), "");
    pause = std::chrono::milliseconds{100};
    send("jjjjjj\rjjjjjj\rjjjjjj");
    EXPECT_EQ(settle(), "Enter; Enter; ");
    EXPECT_EQ(m_frame.run("expect(0, keys)"), "");
    // Typing again.
    send(std::string(EventQueue::maxTyped, 'j'));
    settle();
    EXPECT_EQ(m_frame.run("expect(16, keys)"), "");
    // All of it is text in a field.
    clickField();
    send("\x1b[200~j\x1b[201~" + std::string(40, 'x'));
    send("yz");
    settle();
    EXPECT_EQ(m_frame.run("expect('j' .. ('x'):rep(40) .. 'yz', s.name)"), "");
}

TEST_F(SendToImGui, TabAndSpaceReachTheOtherControls) {
    clickField();
    send("\t ");
    settle();
    EXPECT_EQ(m_frame.run("expect(true, s.ticked)"), "");
    EXPECT_EQ(m_frame.run("expect('', s.name)"), "");
    send("\t\r");
    settle();
    EXPECT_EQ(m_frame.run("expect(1, s.clicks)"), "");
}

TEST_F(SendToImGui, TheMouseIsAtTheCenterOfItsCell) {
    sendToImGui(mouse(MouseKind::Move, 3, 2));
    settle();
    EXPECT_FLOAT_EQ(ImGui::GetIO().MousePos.x, 28.0f);
    EXPECT_FLOAT_EQ(ImGui::GetIO().MousePos.y, 40.0f);
}

TEST_F(SendToImGui, TheMousesModifiersLastUntilTheNextReport) {
    sendToImGui(wheel(4, 2, 0, 1, shift));
    int scrolled = 0;
    m_inFrame = [&] {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel == 0 && io.MouseWheelH == 0) return;
        ++scrolled;
        EXPECT_TRUE(io.KeyShift);
    };
    settle();
    m_inFrame = {};
    EXPECT_EQ(scrolled, 1);
    sendToImGui(mouse(MouseKind::Move, 5, 2));
    settle();
    EXPECT_FALSE(ImGui::GetIO().KeyShift);
}

#ifdef IMLUI_TERMINAL_SCREEN_CHILD

// ------------------------------------------------------------------ a Screen in a pseudo console

std::string child(std::string_view arguments) {
    return std::format("\"{}\" {}", IMLUI_TERMINAL_SCREEN_CHILD, arguments);
}

TEST(ScreenInAConsole, ShowsReadsAndResizes) {
    test::PseudoConsole console{child("echo"), 60, 20};
    ASSERT_TRUE(console.waitForOutput("size=60x20;")) << testing::PrintToString(console.output());
    const auto typed = [&](std::string_view bytes, std::string_view expected) {
        console.type(bytes);
        EXPECT_TRUE(console.waitForOutput(expected, std::chrono::seconds{5}))
            << testing::PrintToString(bytes) << "\n"
            << testing::PrintToString(console.output());
    };
    typed("a", "<61>");
    typed("é\U0001F600", "<c3a9f09f9880>");
    typed("\x03", "<03>"); // Ctrl+C is a key
    typed("\x1b[A", "<1b5b41>");
    typed("\x1b[<35;5;6M", "<1b5b3c33353b353b364d>");
    typed("\x1b[200~hi\x1b[201~", "<1b5b3230307e68691b5b3230317e>");
    // As Windows Terminal sends keys (win32-input-mode, which the pseudo console asks for): code; scan code; character;
    // down; modifiers; count. Shift alone types nothing.
    typed("\x1b[16;42;0;1;16;1_\x1b[65;30;65;1;16;1_\x1b[65;30;65;0;16;1_\x1b[16;42;0;0;0;1_", "<41>");
    typed("\x1b[27;1;27;1;0;1_\x1b[27;1;27;0;0;1_", "<1b>");
    typed("\x1b[38;72;0;1;264;1_", "<1b5b313b3541>"); // Ctrl+Up
    typed("\x1b[32;57;0;1;8;1_", "<00>");             // Ctrl+Space
    typed("\x1b[9;15;9;1;16;1_", "<1b5b5a>");         // Shift+Tab
    console.resize(50, 18);
    EXPECT_TRUE(console.waitForOutput("size=50x18;")) << testing::PrintToString(console.output());
    typed("b", "<62>");
    console.type("q");
    EXPECT_EQ(console.waitForExit(), 0u);
    EXPECT_NE(console.output().find("漢"), std::string::npos);
}

TEST(ScreenInAConsole, WakeEndsARead) {
    test::PseudoConsole console{child("wake"), 60, 12};
    EXPECT_EQ(console.waitForExit(), 0u) << testing::PrintToString(console.output());
}

TEST(ScreenInAConsole, EndsWithItsWindow) {
    test::PseudoConsole console{child("echo"), 60, 12};
    ASSERT_TRUE(console.waitForOutput("size=60x12;")) << testing::PrintToString(console.output());
    console.close();
    EXPECT_TRUE(console.waitForExit(std::chrono::seconds{5}).has_value());
}

TEST(ScreenInAConsole, TheDemoStartsAndQuits) {
    test::PseudoConsole console{std::format("\"{}\"", IMLUI_TERMINAL_DEMO), 80, 24};
    ASSERT_TRUE(console.waitForOutput("\x1b[?2026l")) << testing::PrintToString(console.output()); // a frame
    console.type("\x11");                                                                          // Ctrl+Q
    EXPECT_EQ(console.waitForExit(), 0u) << testing::PrintToString(console.output());
    EXPECT_TRUE(console.waitForOutput("\x1b[?1049l"));
}

TEST(ScreenInAConsole, AProgramWithBothBackendsPicksTheTerminal) {
    test::PseudoConsole console{std::format("\"{}\" --backend tui", IMLUI_BOTH_DEMO), 80, 24};
    ASSERT_TRUE(console.waitForOutput("imlui in a terminal")) << testing::PrintToString(console.output());
    // That may be the title alone, sent before the first frame: a shortcut takes keys from the one after it.
    ASSERT_TRUE(console.waitForOutput("Greet")) << testing::PrintToString(console.output());
    console.type("\x11"); // Ctrl+Q
    EXPECT_EQ(console.waitForExit(), 0u) << testing::PrintToString(console.output());
}

TEST(ScreenInAConsole, AnotherSkinDrawsWhereTheTerminalsIsntLinked) {
    test::PseudoConsole console{std::format("\"{}\"", IMLUI_TERMINAL_FLUENT_DEMO), 100, 40};
    ASSERT_TRUE(console.waitForOutput("Greet")) << testing::PrintToString(console.output());
    console.type("\x11"); // Ctrl+Q
    EXPECT_EQ(console.waitForExit(), 0u) << testing::PrintToString(console.output());
}

/// A script in a folder of its own, for the demo's program to run instead of its app.
class ScriptFile {
public:
    explicit ScriptFile(std::string_view body)
        : m_folder{std::filesystem::temp_directory_path() /
                   std::format("imlui_terminal_script_{}", std::random_device{}())} {
        std::filesystem::create_directories(m_folder);
        write(body);
    }
    ~ScriptFile() {
        std::error_code ignored;
        std::filesystem::remove_all(m_folder, ignored);
    }
    ScriptFile(const ScriptFile&) = delete;
    ScriptFile& operator=(const ScriptFile&) = delete;

    void write(std::string_view body) const { std::ofstream{m_folder / "main.lua", std::ios::binary} << body; }
    [[nodiscard]] std::string folder() const { return m_folder.string(); }
    [[nodiscard]] std::string command() const {
        return std::format("\"{}\" \"{}\"", IMLUI_TERMINAL_DEMO, (m_folder / "main.lua").string());
    }

private:
    std::filesystem::path m_folder;
};

TEST(ScreenInAConsole, CtrlCIsTheAppsKeyWhereItWantsIt) {
    const ScriptFile script{R"(
        local s = state { copied = false }
        return ApplicationWindow {
            Shortcut { "Ctrl+C", onActivated = function() s.copied = true end },
            Shortcut { "Ctrl+X", onActivated = function() window:close() end },
            Text { text = function() return s.copied and "TAKEN" or "ready" end },
        })"};
    test::PseudoConsole console{script.command(), 80, 24};
    ASSERT_TRUE(console.waitForOutput("ready")) << testing::PrintToString(console.output());
    console.type("\x03");
    EXPECT_TRUE(console.waitForOutput("TAKEN")) << testing::PrintToString(console.output());
    console.type("\x11"); // nor does Ctrl+Q mean anything here
    EXPECT_FALSE(console.waitForExit(std::chrono::milliseconds{500}).has_value());
    console.type("\x18"); // Ctrl+X
    EXPECT_EQ(console.waitForExit(), 0u);
}

// Its characters have one size, and the terminal zooms by itself.
TEST(ScreenInAConsole, TheAppDoesntZoom) {
    const ScriptFile script{R"(
        local s = state { shown = "ready" }
        window.zoom = 2
        return ApplicationWindow {
            Shortcut { "Ctrl+WheelUp", onActivated = function() window:zoomBy(1) end },
            Shortcut { "Ctrl+X",
                       onActivated = function() s.shown = "ZOOM" .. math.floor(window.zoom * 100) .. "%" end },
            Text { text = bind(s, "shown") },
        })"};
    test::PseudoConsole console{script.command(), 80, 24};
    ASSERT_TRUE(console.waitForOutput("ready")) << testing::PrintToString(console.output());
    console.type("\x1b[<80;5;5M"); // Ctrl + wheel
    console.type("\x18");          // Ctrl+X
    EXPECT_TRUE(console.waitForOutput("ZOOM100%")) << testing::PrintToString(console.output());
}

// A held key repeats faster than the terminal is drawn. Its repeats don't pile up and go on after it is let go, and
// none is lost: each is two frames (the press, the release), which don't wait for each other.
TEST(ScreenInAConsole, AHeldKeysRepeatsDontPileUp) {
    const ScriptFile script{R"(
        local s = state { count = 0 }
        return ApplicationWindow {
            Shortcut { "DownArrow", onActivated = function() s.count = s.count + 1 end },
            Text { text = function() return s.count == 0 and "ready" or s.count == 100 and "HUNDRED" or "-" end },
        })"};
    test::PseudoConsole console{script.command(), 80, 24};
    ASSERT_TRUE(console.waitForOutput("ready")) << testing::PrintToString(console.output());
    std::string held;
    for (int i = 0; i < 100; ++i)
        held += "\x1b[B";
    console.type(held);
    EXPECT_TRUE(console.waitForOutput("HUNDRED", std::chrono::seconds{3})) // 6.6 s at a frame every 33 ms
        << testing::PrintToString(console.output());
}

TEST(ScreenInAConsole, AnEditedScriptReloads) {
    // Words with no letter in the same place: only the cells that change are sent.
    const ScriptFile script{R"(return ApplicationWindow { Text { "before" } })"};
    {
        test::PseudoConsole console{script.command(), 80, 24};
        ASSERT_TRUE(console.waitForOutput("before")) << testing::PrintToString(console.output());
        script.write(R"(return ApplicationWindow { Text { "MINUS" } })");
        EXPECT_TRUE(console.waitForOutput("MINUS")) << testing::PrintToString(console.output());
        script.write("return ApplicationWindow { oops( }"); // shown over the app, which stays
        EXPECT_TRUE(console.waitForOutput("Dismiss")) << testing::PrintToString(console.output());
        script.write(R"(return ApplicationWindow { Text { "TALKY" } })");
        EXPECT_TRUE(console.waitForOutput("TALKY")) << testing::PrintToString(console.output());
        console.type("\x03"); // Ctrl+C, which nothing in the app takes
        EXPECT_EQ(console.waitForExit(), 0u);
    }
}

// The file picker is the script's that asked: gone with it, and the new one's keys are its own.
TEST(ScreenInAConsole, AReloadTakesTheFilePickerAway) {
    const std::string_view app = R"(
        local s = state {{ text = "before" }}
        {}
        return ApplicationWindow {{
            Shortcut {{ "Z", onActivated = function() s.text = "TAKEN" end }},
            Shortcut {{ "Ctrl+X", onActivated = function() window:close() end }},
            Text {{ text = function() return s.text end }},
        }})";
    const ScriptFile script{std::vformat(app, std::make_format_args("pickFolder { title = 'Which one' }"))};
    test::PseudoConsole console{script.command(), 80, 24};
    ASSERT_TRUE(console.waitForOutput("Which one")) << testing::PrintToString(console.output());
    ASSERT_TRUE(console.waitForOutput("Choose")) << testing::PrintToString(console.output());
    console.type("z"); // the picker's
    EXPECT_FALSE(console.waitForOutput("TAKEN", std::chrono::milliseconds{300}));
    script.write(std::vformat(app, std::make_format_args("s.text = 'MINUS'")));
    EXPECT_TRUE(console.waitForOutput("MINUS")) << testing::PrintToString(console.output());
    console.type("z");
    EXPECT_TRUE(console.waitForOutput("TAKEN")) << testing::PrintToString(console.output());
    console.type("\x18"); // Ctrl+X
    EXPECT_EQ(console.waitForExit(), 0u);
}

TEST(ScreenInAConsole, TheAppEndsWithItsFilePickerOpen) {
    const ScriptFile script{""};
    script.write(std::format(R"(
        pickFile {{ folder = [[{}]] }}
        return ApplicationWindow {{ Shortcut {{ "Ctrl+X", scope = "app", onActivated = function() window:close() end }},
                                   Text {{ "app" }} }})",
                             script.folder()));
    test::PseudoConsole console{script.command(), 80, 24};
    ASSERT_TRUE(console.waitForOutput("Open a file")) << testing::PrintToString(console.output());
    ASSERT_TRUE(console.waitForOutput("main.lua"))
        << testing::PrintToString(console.output()); // read in the background
    console.type("\x18");                            // Ctrl+X, the app's: of scope "app"
    EXPECT_EQ(console.waitForExit(), 0u) << testing::PrintToString(console.output());
}

class ScreenGivesBack : public testing::TestWithParam<std::pair<const char*, const char*>> {};
TEST_P(ScreenGivesBack, TheConsoleAsItWas) {
    const auto [way, code] = GetParam();
#if __has_feature(address_sanitizer)
    if (way == std::string_view{"crash"}) GTEST_SKIP() << "ASan ends a crashing process before its handlers run";
#endif
    test::PseudoConsole console{child(std::format("supervise {}", way)), 60, 12};
    EXPECT_TRUE(console.waitForOutput(std::format("code={}; settings=same;", code)))
        << testing::PrintToString(console.output());
    EXPECT_EQ(console.waitForExit(), 0u);
    const std::string output = console.output();
    EXPECT_NE(output.find("\x1b[?1049h"), std::string::npos) << testing::PrintToString(output);
    EXPECT_NE(output.find("\x1b[?1049l"), std::string::npos) << testing::PrintToString(output);
}
INSTANTIATE_TEST_SUITE_P(Ways, ScreenGivesBack,
                         testing::Values(std::pair{"end", "4"}, std::pair{"exit", "5"}, std::pair{"terminate", "3"},
                                         std::pair{"abort", "3"}, std::pair{"crash", "c0000005"},
                                         std::pair{"break", "c000013a"}),
                         [](const auto& way) { return std::string{way.param.first}; });

// ------------------------------------------------------------------ UI tests watched in a terminal (--watch)

std::string watch(std::string_view arguments) {
    return std::format("\"{}\" --watch {}", IMLUI_TERMINAL_WATCH_TESTS, arguments);
}

constexpr std::string_view screenGivenBack = "\x1b[?1049l";

/// What the program printed once it gave the screen back, up to a line with `last`: the console hands lines on after
/// the program's end.
std::string reportOf(test::PseudoConsole& console, std::string_view last) {
    EXPECT_TRUE(console.waitForOutput(screenGivenBack));
    EXPECT_TRUE(console.waitForOutput(last)) << last;
    const std::string output = console.output();
    const std::size_t at = output.find(screenGivenBack);
    return at == std::string::npos ? "no end of the picture in: " + testing::PrintToString(output) : output.substr(at);
}

/// Types `bytes` until the app shows `word`: an action is held for the step key a moment after the frame before it.
bool typeUntil(test::PseudoConsole& console, std::string_view bytes, std::string_view word) {
    for (int i = 0; i < 8; ++i) {
        console.type(bytes);
        if (console.waitForOutput(word, std::chrono::seconds{3})) return true;
    }
    return false;
}
/// Presses Enter until the program ends.
std::optional<unsigned> enterUntilExit(test::PseudoConsole& console) {
    std::optional<unsigned> code;
    for (int i = 0; i < 8 && !code; ++i) {
        console.type("\r");
        code = console.waitForExit(std::chrono::seconds{3});
    }
    return code;
}

TEST(WatchedInAConsole, ReportsWhenTheScreenIsGivenBack) {
    test::PseudoConsole console{
        std::format("\"{}\" --backend tui --watch --slow 0 --no-pause", IMLUI_TERMINAL_UI_TESTS), 80, 24};
    EXPECT_EQ(console.waitForExit(std::chrono::seconds{60}), 0u);
    const std::string report = reportOf(console, "] 7 tests.");
    const std::string output = console.output();
    EXPECT_EQ(output.substr(0, output.find(screenGivenBack)).find("[ RUN"), std::string::npos);
    std::size_t at = 0;
    for (const std::string_view line :
         {"[ RUN      ] app_test.lua::the form greets", "[       OK ] app_test.lua::the form",
          "[ RUN      ] screen_test.lua::a snapshot", "7 UI tests ran.", "] 7 tests."}) {
        at = report.find(line, at);
        ASSERT_NE(at, std::string::npos) << line << "\n" << report;
    }
}

TEST(WatchedInAConsole, StepsWhenToldAndTheAppGetsNoneOfThePersonsInput) {
    test::PseudoConsole console{watch("--step --slow 0 --filter steps"), 100, 40};
    ASSERT_TRUE(console.waitForOutput("ready")) << testing::PrintToString(console.output());
    EXPECT_FALSE(console.waitForOutput("FIRST", std::chrono::milliseconds{700}));
    ASSERT_TRUE(typeUntil(console, " ", "FIRST")) << testing::PrintToString(console.output());
    console.type("xyz\x1b[200~pasted\x1b[201~\t");           // the field has the focus
    console.type("\x1b[<0;5;30M\x1b[<0;5;30m\x1b[<65;5;5M"); // and the mouse
    EXPECT_FALSE(console.waitForExit(std::chrono::milliseconds{500}).has_value());
    EXPECT_EQ(enterUntilExit(console), 0u) << reportOf(console, " ran.");
}

TEST(WatchedInAConsole, TheTestsOwnInputReachesTheApp) {
    test::PseudoConsole console{watch("--slow 0 --no-pause --filter \"its own\""), 100, 40};
    EXPECT_EQ(console.waitForExit(), 0u) << reportOf(console, " ran.");
}

TEST(WatchedInAConsole, TheTestsRunAtTheTerminalsSize) {
    test::PseudoConsole console{watch("--slow 0 --no-pause --filter \"says its size\""), 100, 40};
    EXPECT_EQ(console.waitForExit(), 0u) << reportOf(console, " ran.");
    EXPECT_EQ(test::runWithoutConsole(watch("--size 80x24")), 2u);
}

TEST(WatchedInAConsole, TheCaptionStaysInViewWhenTheAppIsLarger) {
    test::PseudoConsole console{watch("--slow 0 --filter \"breaks when larger\""), 80, 24};
    EXPECT_TRUE(console.waitForOutput("Enter:")) << testing::PrintToString(console.output()); // the caption's keys
    EXPECT_EQ(enterUntilExit(console), 1u);
}

TEST(WatchedInAConsole, TheTextIsTheAppsAlone) {
    test::PseudoConsole console{watch("--slow 0 --no-pause --filter \"on top\""), 100, 40};
    EXPECT_EQ(console.waitForExit(), 0u) << reportOf(console, " ran.");
}

TEST(WatchedInAConsole, AnExceptionEndsTheRunWithItsReport) {
    test::PseudoConsole console{watch("--slow 0 --filter throws"), 100, 40};
    EXPECT_EQ(console.waitForExit(), 1u);
    const std::string report = reportOf(console, "didn't run.");
    EXPECT_NE(report.find("an exception ended the run: thrown on purpose"), std::string::npos) << report;
    EXPECT_NE(report.find("[ STOPPED  ] watch_test.lua::throws"), std::string::npos) << report;
}

TEST(WatchedInAConsole, ACrashNamesItsTest) {
    test::PseudoConsole console{watch("--slow 0 --filter dies"), 100, 40};
    EXPECT_EQ(console.waitForExit(), 3u);
    static_cast<void>(reportOf(console, "The program ended in the middle of watch_test.lua::dies"));
}

class WatchedStops : public testing::TestWithParam<std::pair<const char*, const char*>> {};
TEST_P(WatchedStops, TheRunAtOnce) {
    // In a wait of ten minutes, for real.
    test::PseudoConsole console{watch("--slow 0 --max-wait 600000 --filter waits"), 100, 40};
    ASSERT_TRUE(console.waitForOutput("SLEEP")) << testing::PrintToString(console.output());
    console.type(GetParam().second);
    EXPECT_EQ(console.waitForExit(std::chrono::seconds{10}), 1u);
    const std::string report = reportOf(console, "Stopped: 1 UI test didn't run.");
    EXPECT_NE(report.find("[ STOPPED  ] watch_test.lua::waits"), std::string::npos) << report;
}
INSTANTIATE_TEST_SUITE_P(Keys, WatchedStops, testing::Values(std::pair{"Escape", "\x1b"}, std::pair{"CtrlC", "\x03"}),
                         [](const auto& key) { return std::string{key.param.first}; });

TEST(WatchedInAConsole, AFailureLeavesTheMouseToThePerson) {
    test::PseudoConsole console{watch("--slow 0 --filter fails"), 100, 40};
    ASSERT_TRUE(console.waitForOutput("FAILS")) << testing::PrintToString(console.output());
    EXPECT_FALSE(console.waitForExit(std::chrono::milliseconds{500}).has_value()); // shown until the person goes on
    EXPECT_TRUE(typeUntil(console, "\x1b[<0;5;30M\x1b[<0;5;30m", "mouse")) << testing::PrintToString(console.output());
    EXPECT_EQ(enterUntilExit(console), 1u);
    const std::string report = reportOf(console, "listed below:");
    EXPECT_NE(report.find("expected 42, got 0"), std::string::npos) << report;
    EXPECT_NE(report.find("[  FAILED  ] watch_test.lua::fails"), std::string::npos) << report;
}

TEST(WatchedInAConsole, WithoutATerminalTheRunFails) {
    EXPECT_EQ(test::runWithoutConsole(watch("--slow 0 --no-pause --filter \"its own\"")), 1u);
}

TEST(ScreenInAConsole, NoConsoleThrows) { EXPECT_EQ(test::runWithoutConsole(child("none")), 42u); }

#endif

} // namespace
