// What a KeyHints shows, before it is drawn: its hints put in order (higher priority first, ties in the order they
// came), neighbours with the same text merged into one hint with all their keys (↑ "move" and ↓ "move" are "↑↓ move"),
// and the ones that fit picked in that order, a hint too wide skipped for the next ones.
export module imlui.features.keyhints.hint_list;

import std;

import imlui.features.keyhints.look;
import imlui.input.key_chord;

export namespace imlui::keyhints {

/// A hint and what a click on it does.
struct HintEntry {
    KeyHint hint;            ///< its key (keys, once merged) and its text
    std::string description; ///< shown in a vertical list instead of the text when set
    double priority = 0.0;
    std::uint64_t shortcut = 0;         ///< the Shortcut element (its objectId()) a click runs; 0: none
    int modelIndex = 0;                 ///< the entry of the `model` list (from 1) whose onActivated() a click calls; 0: none
    std::optional<ShortcutInput> press; ///< else the key a click presses (a hint-only Shortcut's, a model entry's)
};

/// `entries` in order (a stable sort on priority, highest first), each run of neighbours with the same hint text
/// merged into its first: the keys of the others appended, its own description, priority and click kept.
[[nodiscard]] std::vector<HintEntry> orderAndMerge(std::vector<HintEntry> entries);

/// Which of `sizes` fit into `room` taken in order, each after those taken: their indices. One that doesn't fit is
/// skipped, and a later, smaller one may still fit.
[[nodiscard]] std::vector<std::size_t> fitInOrder(std::span<const float> sizes, float room);

} // namespace imlui::keyhints

module :private;

namespace imlui::keyhints {

std::vector<HintEntry> orderAndMerge(std::vector<HintEntry> entries) {
    std::ranges::stable_sort(entries, std::greater{}, &HintEntry::priority);
    std::vector<HintEntry> out;
    out.reserve(entries.size());
    for (HintEntry& e : entries) {
        if (!out.empty() && out.back().hint.text == e.hint.text) {
            std::vector<HintKey>& keys = out.back().hint.keys;
            keys.insert(keys.end(), std::make_move_iterator(e.hint.keys.begin()),
                        std::make_move_iterator(e.hint.keys.end()));
            continue;
        }
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<std::size_t> fitInOrder(std::span<const float> sizes, float room) {
    std::vector<std::size_t> out;
    float used = 0.0f;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        if (used + sizes[i] > room + 0.01f) continue; // a hundredth of a pixel: what a sum of floats is off by
        used += sizes[i];
        out.push_back(i);
    }
    return out;
}

} // namespace imlui::keyhints
