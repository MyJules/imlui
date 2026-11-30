// Icons: the Material Icons font and its name -> codepoint table, and the Fluent design's Fluent UI System Icons
// (bundled, a subset of Microsoft's MIT-licensed icon font) for the Material names it maps.
export module imlui.theme.icons;

import std;

import imgui;
import imlui.log;
import imlui.resources;
import imlui.theme.font_check;

export namespace imlui {

/// Loads Material Icons Round and its name -> codepoint table (`imlui:/fonts/MaterialIconsRound-Regular.otf`,
/// `.codepoints`), and Fluent UI System Icons with its own (`imlui:/fonts/FluentSystemIcons-Regular.ttf`,
/// `.codepoints`), from `resources`, which must outlive the font atlas (see loadFonts()). Call after loadFonts()
/// (which clears the font atlas).
void loadIcons(const Resources& resources);

/// The icon font, or nullptr if it could not be loaded.
[[nodiscard]] ImFont* iconFont();

/// UTF-8 for a Material icon name ("home", "add", ...); empty if unknown or beyond Unicode.
[[nodiscard]] std::string iconText(std::string_view name);

[[nodiscard]] bool hasIcon(std::string_view name);

/// Draws the Material icon names with Fluent UI System Icons where the table maps them (`on`: design "fluent", set by
/// the theme between frames). Names it doesn't map stay Material's.
void useFluentIcons(bool on);
/// Fluent UI System Icons while useFluentIcons is on and the font loaded; nullptr otherwise.
[[nodiscard]] ImFont* fluentIconFont();

/// The glyph an icon name draws with: its font, its UTF-8 text, and whether it is a Fluent UI System Icons glyph
/// (centered on its ink box, as its glyphs don't share Material's baseline). Empty text for an unknown name.
struct IconGlyph {
    ImFont* font = nullptr;
    std::string text;
    unsigned code = 0;
    bool fluent = false;
};
/// `pixels` picks the Fluent icon's design size (16, 20 or 24px: each is drawn for its size), the nearest it has.
[[nodiscard]] IconGlyph iconGlyph(std::string_view name, float pixels = 20.0f);
/// The Fluent UI System Icons name Material icon `name` maps to ("settings" -> "settings", "close" -> "dismiss"),
/// empty when it has none.
[[nodiscard]] std::string_view fluentIconName(std::string_view name);
/// The code point of the Fluent icon Material name `name` maps to, at the design size nearest `pixels` that the
/// loaded font has; 0 when the name isn't mapped or the font isn't loaded.
[[nodiscard]] unsigned fluentIconCode(std::string_view name, float pixels = 20.0f);
/// How many Material names the Fluent table maps.
[[nodiscard]] std::size_t fluentIconCount();

} // namespace imlui

module :private;

namespace imlui {

namespace {
ImFont* icons = nullptr;
ResourceData iconBytes; ///< the font's data, which the atlas points into without a copy
/// Hashes std::string and std::string_view alike, so a lookup by name doesn't build a std::string.
struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view name) const noexcept { return std::hash<std::string_view>{}(name); }
};
using CodeTable = std::unordered_map<std::string, unsigned, NameHash, std::equal_to<>>;
CodeTable iconCodes;

bool fluentOn = false;
ImFont* fluentFont = nullptr;
ResourceData fluentBytes; ///< the font's data, as iconBytes
CodeTable fluentCodes;    ///< "<fluent name>_<size>" -> code point, from the subset's codepoints file

/// Material icon names -> Fluent UI System Icons names (https://github.com/microsoft/fluentui-system-icons): the
/// common ones. tools/fonts/subset_fluent_icons.py reads the Fluent names from here to make the bundled subset; run it
/// after changing the table. Sorted by Material name, for the binary search.
constexpr std::pair<std::string_view, std::string_view> fluentNames[] = {
    {"account_circle", "person_circle"},
    {"add", "add"},
    {"add_box", "add_square"},
    {"add_circle", "add_circle"},
    {"alarm", "clock_alarm"},
    {"announcement", "megaphone"},
    {"apps", "apps"},
    {"archive", "archive"},
    {"arrow_back", "arrow_left"},
    {"arrow_downward", "arrow_down"},
    {"arrow_drop_down", "caret_down"},
    {"arrow_drop_up", "caret_up"},
    {"arrow_forward", "arrow_right"},
    {"arrow_left", "caret_left"},
    {"arrow_right", "caret_right"},
    {"arrow_upward", "arrow_up"},
    {"attach_file", "attach"},
    {"attach_money", "money"},
    {"autorenew", "arrow_sync"},
    {"backspace", "backspace"},
    {"badge", "contact_card"},
    {"bar_chart", "data_bar_vertical"},
    {"block", "prohibited"},
    {"book", "book"},
    {"bookmark", "bookmark"},
    {"bookmark_border", "bookmark"},
    {"broken_image", "image_off"},
    {"brush", "paint_brush"},
    {"bug_report", "bug"},
    {"build", "wrench"},
    {"cached", "arrow_sync"},
    {"calendar_today", "calendar_ltr"},
    {"call", "call"},
    {"camera_alt", "camera"},
    {"campaign", "megaphone"},
    {"cancel", "dismiss_circle"},
    {"chat", "chat"},
    {"check", "checkmark"},
    {"check_box", "checkbox_checked"},
    {"check_box_outline_blank", "checkbox_unchecked"},
    {"check_circle", "checkmark_circle"},
    {"chevron_left", "chevron_left"},
    {"chevron_right", "chevron_right"},
    {"clear", "dismiss"},
    {"close", "dismiss"},
    {"close_fullscreen", "arrow_minimize"},
    {"cloud", "cloud"},
    {"cloud_download", "cloud_arrow_down"},
    {"cloud_upload", "cloud_arrow_up"},
    {"code", "code"},
    {"colorize", "eyedropper"},
    {"computer", "laptop"},
    {"content_copy", "copy"},
    {"content_cut", "cut"},
    {"content_paste", "clipboard_paste"},
    {"contrast", "dark_theme"},
    {"dark_mode", "weather_moon"},
    {"dashboard", "board"},
    {"date_range", "calendar_month"},
    {"delete", "delete"},
    {"description", "document_text"},
    {"desktop_windows", "desktop"},
    {"dns", "server"},
    {"done", "checkmark"},
    {"download", "arrow_download"},
    {"drafts", "drafts"},
    {"drag_handle", "re_order_dots_horizontal"},
    {"edit", "edit"},
    {"email", "mail"},
    {"emoji_emotions", "emoji"},
    {"error", "error_circle"},
    {"error_outline", "error_circle"},
    {"event", "calendar"},
    {"exit_to_app", "sign_out"},
    {"expand_less", "chevron_up"},
    {"expand_more", "chevron_down"},
    {"explore", "compass_northwest"},
    {"fast_forward", "fast_forward"},
    {"fast_rewind", "rewind"},
    {"favorite", "heart"},
    {"favorite_border", "heart"},
    {"file_copy", "document_copy"},
    {"filter_alt", "filter"},
    {"filter_list", "filter"},
    {"first_page", "arrow_previous"},
    {"flag", "flag"},
    {"flash_on", "flash"},
    {"folder", "folder"},
    {"folder_open", "folder_open"},
    {"format_bold", "text_bold"},
    {"format_italic", "text_italic"},
    {"format_list_bulleted", "text_bullet_list_ltr"},
    {"format_paint", "paint_bucket"},
    {"format_underlined", "text_underline"},
    {"fullscreen", "full_screen_maximize"},
    {"fullscreen_exit", "full_screen_minimize"},
    {"grid_view", "grid"},
    {"group", "people"},
    {"help", "question_circle"},
    {"help_outline", "question_circle"},
    {"history", "history"},
    {"home", "home"},
    {"image", "image"},
    {"inbox", "mail_inbox"},
    {"info", "info"},
    {"key", "key"},
    {"keyboard", "keyboard"},
    {"keyboard_arrow_down", "chevron_down"},
    {"keyboard_arrow_left", "chevron_left"},
    {"keyboard_arrow_right", "chevron_right"},
    {"keyboard_arrow_up", "chevron_up"},
    {"label", "tag"},
    {"language", "globe"},
    {"last_page", "arrow_next"},
    {"layers", "layer"},
    {"light_mode", "weather_sunny"},
    {"lightbulb", "lightbulb"},
    {"link", "link"},
    {"list", "list"},
    {"location_on", "location"},
    {"lock", "lock_closed"},
    {"lock_open", "lock_open"},
    {"logout", "sign_out"},
    {"loop", "arrow_repeat_all"},
    {"mail", "mail"},
    {"map", "map"},
    {"menu", "navigation"},
    {"mic", "mic"},
    {"more_horiz", "more_horizontal"},
    {"more_vert", "more_vertical"},
    {"music_note", "music_note_2"},
    {"note", "note"},
    {"notifications", "alert"},
    {"notifications_off", "alert_off"},
    {"open_in_full", "arrow_maximize"},
    {"open_in_new", "open"},
    {"palette", "color"},
    {"pause", "pause"},
    {"pending", "more_circle"},
    {"people", "people"},
    {"person", "person"},
    {"person_add", "person_add"},
    {"person_outline", "person"},
    {"phone", "call"},
    {"photo", "image"},
    {"picture_as_pdf", "document_pdf"},
    {"pie_chart", "data_pie"},
    {"place", "location"},
    {"play_arrow", "play"},
    {"power_settings_new", "power"},
    {"print", "print"},
    {"push_pin", "pin"},
    {"redo", "arrow_redo"},
    {"refresh", "arrow_clockwise"},
    {"remove", "subtract"},
    {"reply", "arrow_reply"},
    {"save", "save"},
    {"schedule", "clock"},
    {"search", "search"},
    {"security", "shield"},
    {"send", "send"},
    {"settings", "settings"},
    {"share", "share"},
    {"shopping_cart", "cart"},
    {"show_chart", "data_line"},
    {"skip_next", "next"},
    {"skip_previous", "previous"},
    {"smartphone", "phone"},
    {"sort", "arrow_sort"},
    {"star", "star"},
    {"star_border", "star"},
    {"star_outline", "star"},
    {"stop", "stop"},
    {"storage", "database"},
    {"supervisor_account", "people_team"},
    {"sync", "arrow_sync"},
    {"table_chart", "table"},
    {"terminal", "window_console"},
    {"thumb_down", "thumb_dislike"},
    {"thumb_up", "thumb_like"},
    {"timer", "timer"},
    {"today", "calendar_today"},
    {"translate", "translate"},
    {"tune", "options"},
    {"undo", "arrow_undo"},
    {"unfold_more", "chevron_up_down"},
    {"upload", "arrow_upload"},
    {"verified", "checkmark_starburst"},
    {"visibility", "eye"},
    {"visibility_off", "eye_off"},
    {"volume_down", "speaker_1"},
    {"volume_off", "speaker_mute"},
    {"volume_up", "speaker_2"},
    {"warning", "warning"},
    {"widgets", "apps"},
    {"wifi", "wifi_1"},
    {"zoom_in", "zoom_in"},
    {"zoom_out", "zoom_out"},
};

static_assert(std::ranges::is_sorted(fluentNames, {}, &std::pair<std::string_view, std::string_view>::first));

std::string utf8(unsigned c) {
    std::string out;
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x110000) {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

/// Adds the icon font `name` from `resources` to the atlas, keeping its bytes in `bytes`; nullptr (logged) when it is
/// missing or broken.
ImFont* addIconFont(const Resources& resources, std::string_view name, ResourceData& bytes) {
    bytes = {};
    auto read = resources.read(name);
    if (!read || read->empty()) {
        log::warn("font '{}' not found", name);
        return nullptr;
    }
    if (const auto problem = checkFont(read->bytes())) {
        log::warn("font '{}': {}", name, *problem);
        return nullptr;
    }
    bytes = std::move(*read);
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false; // `bytes` keeps the data alive, like the text fonts' handles
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<std::byte*>(bytes.data()),
                                                              static_cast<int>(bytes.size()), 16.0f, &cfg);
    if (!font) bytes = {};
    return font;
}

/// Reads a codepoints file (one "name hex" pair per line, as Material Icons ships it) into `table`.
void readCodepoints(const Resources& resources, std::string_view name, CodeTable& table) {
    table.clear();
    const auto codepoints = resources.read(name);
    if (!codepoints) {
        log::warn("icon codepoints '{}' not found", name);
        return;
    }
    const std::string_view text = codepoints->text();
    std::vector<std::string_view> words;
    for (std::size_t pos = 0; pos < text.size();) {
        const std::size_t start = text.find_first_not_of(" \t\r\n", pos);
        if (start == std::string_view::npos) break;
        std::size_t end = text.find_first_of(" \t\r\n", start);
        if (end == std::string_view::npos) end = text.size();
        words.push_back(text.substr(start, end - start));
        pos = end;
    }
    for (std::size_t i = 0; i + 1 < words.size(); i += 2) {
        unsigned code = 0;
        const std::string_view hex = words[i + 1];
        const auto [ptr, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), code, 16);
        if (ec == std::errc{} && ptr == hex.data() + hex.size()) table[std::string{words[i]}] = code;
    }
}

} // namespace

void loadIcons(const Resources& resources) {
    // The atlas was cleared (loadFonts()): the icon fonts went with it.
    icons = addIconFont(resources, "imlui:/fonts/MaterialIconsRound-Regular.otf", iconBytes);
    readCodepoints(resources, "imlui:/fonts/MaterialIconsRound-Regular.codepoints", iconCodes);
    fluentFont = addIconFont(resources, "imlui:/fonts/FluentSystemIcons-Regular.ttf", fluentBytes);
    readCodepoints(resources, "imlui:/fonts/FluentSystemIcons-Regular.codepoints", fluentCodes);
}

ImFont* iconFont() { return icons; }

std::string iconText(std::string_view name) {
    auto it = iconCodes.find(name);
    if (it == iconCodes.end()) return {};
    return utf8(it->second);
}

bool hasIcon(std::string_view name) { return !name.empty() && iconCodes.contains(name); }

void useFluentIcons(bool on) { fluentOn = on; }

ImFont* fluentIconFont() { return fluentOn ? fluentFont : nullptr; }

std::string_view fluentIconName(std::string_view name) {
    const auto it =
        std::ranges::lower_bound(fluentNames, name, {}, &std::pair<std::string_view, std::string_view>::first);
    return it != std::ranges::end(fluentNames) && it->first == name ? it->second : std::string_view{};
}

unsigned fluentIconCode(std::string_view name, float pixels) {
    const std::string_view fluent = fluentIconName(name);
    if (fluent.empty()) return 0;
    // The design sizes the subset has, nearest first: 20 at 18..22px, 16 below, 24 above.
    static constexpr std::array<std::array<int, 3>, 3> orders{{{16, 20, 24}, {20, 16, 24}, {24, 20, 16}}};
    const auto& order = orders[pixels < 18.0f ? 0 : pixels <= 22.0f ? 1 : 2];
    std::string key{fluent};
    key += '_';
    const std::size_t base = key.size();
    for (const int size : order) {
        key.resize(base);
        key += std::to_string(size);
        if (const auto it = fluentCodes.find(key); it != fluentCodes.end()) return it->second;
    }
    return 0;
}

std::size_t fluentIconCount() { return std::size(fluentNames); }

IconGlyph iconGlyph(std::string_view name, float pixels) {
    if (ImFont* f = fluentIconFont()) {
        const unsigned code = fluentIconCode(name, pixels);
        if (code != 0 && f->IsGlyphInFont(static_cast<ImWchar>(code))) return {f, utf8(code), code, true};
    }
    const auto it = iconCodes.find(name);
    if (it == iconCodes.end()) return {icons, {}, 0, false};
    return {icons, utf8(it->second), it->second, false};
}

} // namespace imlui
