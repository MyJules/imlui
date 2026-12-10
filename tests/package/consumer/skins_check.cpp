// The skins and icon packs a program links (cmake/ImluiSkins.cmake), as an app's build chooses them (imlui_set_skins):
// consumer_skins chooses Fluent and Material, Fluent first, so both are registered, Fluent is the default design and it
// links both packs; consumer_material chooses Material only and gets the pack "material" alone; consumer_fluent chooses
// Fluent only and gets Fluent alone, its design the default, with no Material design nor Material Icons;
// consumer_plain chooses the app's own skin (src/skin/, derived from MaterialSkin) alone, with Material's pack. Each exits
// with 0 when it has the skins and packs it should. tests/package/run.cmake runs them.
import std;
import imlui;

int main() {
    std::vector<std::string_view> packs;
    for (const imlui::LinkedIconPack& pack : imlui::linkedIconPacks())
        packs.push_back(pack.name);
    std::vector<std::string_view> linked;
    for (const imlui::LinkedSkin& skin : imlui::linkedSkins())
        linked.push_back(skin.name);
    const std::vector<std::string> skins = imlui::skinNames(); // registers them first (also done before main())
    const std::string_view design = imlui::theme().design;
#if CONSUMER_MATERIAL_ONLY
    const bool ok = skins == std::vector<std::string>{"material"} &&
                    linked == std::vector<std::string_view>{"material"} && design == "material" &&
                    packs == std::vector<std::string_view>{"material"};
#elif CONSUMER_PLAIN_ONLY
    const bool ok = skins == std::vector<std::string>{"plain"} && linked == std::vector<std::string_view>{"plain"} &&
                    design == "plain" && imlui::skin().name() == "plain" &&
                    packs == std::vector<std::string_view>{"material"};
#elif CONSUMER_FLUENT_ONLY
    const bool ok = skins == std::vector<std::string>{"fluent"} && linked == std::vector<std::string_view>{"fluent"} &&
                    design == "fluent" && packs == std::vector<std::string_view>{"fluent"};
#else
    const bool ok = skins == std::vector<std::string>{"fluent", "material"} &&
                    linked == std::vector<std::string_view>{"fluent", "material"} && design == "fluent" &&
                    packs == std::vector<std::string_view>{"fluent", "material"};
#endif
    std::println("skins: {}, default design: {}, icon packs: {}{}", skins, design, packs,
                 ok ? "" : " (not the expected ones)");
    return ok ? 0 : 1;
}
