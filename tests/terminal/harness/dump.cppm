// A look at the app without a terminal, for pictures of the skin: a script of input, and a grid as a colored page.
export module imlui.tests.terminal.dump;

import std;
import imgui;
import imlui.features.terminal.cells;
import imlui.tests.terminal.host;

export namespace imlui::terminal {

/// Plays `steps`, separated by spaces, a few frames after each. A step may be repeated ("Tab*3").
///   Tab, Shift+Tab, Enter, Space, Escape, Left, Right, Up, Down, Home, End, PageUp, PageDown, Backspace, F1, Ctrl+A
///   ... type:some_text (a '_' is a space), click:column,row, move:column,row, press:column,row (held), release,
///   wheel:lines, seconds:2.5
/// Throws std::runtime_error for a step it doesn't know.
void play(App& app, std::string_view steps);

/// `grid` as an HTML page: its characters in their colors.
[[nodiscard]] std::string htmlOf(const Grid& grid);

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

constexpr float frameSeconds = 1.0f / 60.0f;

void dumpFrames(App& app, int count) {
    for (int i = 0; i < count; ++i)
        app.frame(frameSeconds);
}

template <class T>
T numberOf(std::string_view s, std::string_view step) {
    T v{};
    if (const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), v);
        error != std::errc{} || end != s.data() + s.size())
        throw std::runtime_error{std::format("--play: \"{}\": a number expected", step)};
    return v;
}

std::optional<ImGuiKey> keyNamed(std::string_view name) {
    constexpr std::array<std::pair<std::string_view, ImGuiKey>, 14> keys{{{"Tab", ImGuiKey_Tab},
                                                                          {"Enter", ImGuiKey_Enter},
                                                                          {"Space", ImGuiKey_Space},
                                                                          {"Escape", ImGuiKey_Escape},
                                                                          {"Left", ImGuiKey_LeftArrow},
                                                                          {"Right", ImGuiKey_RightArrow},
                                                                          {"Up", ImGuiKey_UpArrow},
                                                                          {"Down", ImGuiKey_DownArrow},
                                                                          {"Home", ImGuiKey_Home},
                                                                          {"End", ImGuiKey_End},
                                                                          {"PageUp", ImGuiKey_PageUp},
                                                                          {"PageDown", ImGuiKey_PageDown},
                                                                          {"Backspace", ImGuiKey_Backspace},
                                                                          {"Delete", ImGuiKey_Delete}}};
    for (const auto& [known, key] : keys)
        if (known == name) return key;
    if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z')
        return static_cast<ImGuiKey>(ImGuiKey_A + (name[0] - 'A'));
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
        return static_cast<ImGuiKey>(ImGuiKey_0 + (name[0] - '0'));
    if (int n = 0; name.starts_with('F') &&
                   std::from_chars(name.data() + 1, name.data() + name.size(), n).ptr == name.data() + name.size() &&
                   n >= 1 && n <= 12)
        return static_cast<ImGuiKey>(ImGuiKey_F1 + (n - 1));
    return std::nullopt;
}

void pressKey(App& app, std::string_view step) {
    std::string_view name = step;
    std::vector<ImGuiKey> held;
    for (const auto& [prefix, mod] : {std::pair<std::string_view, ImGuiKey>{"Ctrl+", ImGuiMod_Ctrl},
                                      {"Shift+", ImGuiMod_Shift},
                                      {"Alt+", ImGuiMod_Alt}})
        if (name.starts_with(prefix)) {
            held.push_back(mod);
            name.remove_prefix(prefix.size());
        }
    const std::optional<ImGuiKey> key = keyNamed(name);
    if (!key) throw std::runtime_error{std::format("--play: unknown step \"{}\"", step)};
    ImGuiIO& io = ImGui::GetIO();
    for (const ImGuiKey mod : held)
        io.AddKeyEvent(mod, true);
    io.AddKeyEvent(*key, true);
    dumpFrames(app, 1);
    io.AddKeyEvent(*key, false);
    for (const ImGuiKey mod : held)
        io.AddKeyEvent(mod, false);
}

void playStep(App& app, std::string_view step) {
    ImGuiIO& io = ImGui::GetIO();
    const auto colon = step.find(':');
    const std::string_view verb = step.substr(0, colon);
    const std::string_view with = colon == std::string_view::npos ? std::string_view{} : step.substr(colon + 1);
    const auto moveTo = [&] {
        const auto comma = with.find(',');
        if (comma == std::string_view::npos) throw std::runtime_error{std::format("--play: \"{}\": column,row", step)};
        io.AddMousePosEvent((static_cast<float>(numberOf<int>(with.substr(0, comma), step)) + 0.5f) * cellWidth,
                            (static_cast<float>(numberOf<int>(with.substr(comma + 1), step)) + 0.5f) * cellHeight);
        dumpFrames(app, 2);
    };
    if (verb == "type") {
        std::string text{with};
        std::ranges::replace(text, '_', ' ');
        io.AddInputCharactersUTF8(text.c_str());
    } else if (verb == "click") {
        moveTo();
        io.AddMouseButtonEvent(0, true);
        dumpFrames(app, 1);
        io.AddMouseButtonEvent(0, false);
    } else if (verb == "move") {
        moveTo();
    } else if (verb == "press") {
        moveTo();
        io.AddMouseButtonEvent(0, true);
    } else if (verb == "release") {
        io.AddMouseButtonEvent(0, false);
    } else if (verb == "wheel") {
        io.AddMouseWheelEvent(0.0f, numberOf<float>(with, step));
    } else if (verb == "seconds") {
        dumpFrames(app, static_cast<int>(std::lround(numberOf<float>(with, step) / frameSeconds)));
    } else {
        pressKey(app, step);
    }
    dumpFrames(app, 4);
}

std::string cssColor(Rgb c) { return std::format("#{:02x}{:02x}{:02x}", c.r, c.g, c.b); }

} // namespace

void play(App& app, std::string_view steps) {
    for (const auto part : std::views::split(steps, ' ')) {
        std::string_view step{part};
        if (step.empty()) continue;
        int times = 1;
        if (const auto star = step.rfind('*'); star != std::string_view::npos && !step.starts_with("type:")) {
            times = numberOf<int>(step.substr(star + 1), step);
            step = step.substr(0, star);
        }
        for (int i = 0; i < times; ++i)
            playStep(app, step);
    }
}

std::string htmlOf(const Grid& grid) {
    // A box per cell: a character the font lacks, drawn in another one, doesn't move those after it.
    std::string out = "<!DOCTYPE html><meta charset=\"utf-8\"><style>body{margin:0;background:#000}"
                      "pre{margin:0;font:17.07px/20px 'Cascadia Mono',Consolas,monospace;font-size-adjust:none}"
                      "i{display:inline-block;width:10px;height:20px;font-style:normal;vertical-align:top;"
                      "text-align:center;white-space:pre;overflow:visible}</style><pre>";
    for (int y = 0; y < grid.rows(); ++y) {
        for (int x = 0; x < grid.columns(); ++x) {
            const Cell& c = grid.at(x, y);
            if (c.ch == 0) continue;
            const bool wide = x + 1 < grid.columns() && grid.at(x + 1, y).ch == 0;
            const bool caret = grid.cursor && *grid.cursor == std::pair{x, y};
            out += std::format("<i style=\"color:{};background:{}{}{}\">", cssColor(caret ? c.bg : c.fg),
                               cssColor(caret ? c.fg : c.bg), c.bold ? ";font-weight:bold" : "",
                               wide ? ";width:20px" : "");
            if (c.ch == U'<')
                out += "&lt;";
            else if (c.ch == U'&')
                out += "&amp;";
            else
                appendUtf8(out, c.ch);
            out += "</i>";
        }
        out += '\n';
    }
    return out + "</pre>";
}

} // namespace imlui::terminal
