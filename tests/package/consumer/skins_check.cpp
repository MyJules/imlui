// The skins and icon packs a program links (cmake/ImluiSkins.cmake), as an app's build makes them: consumer_skins
// chooses none, so it links every skin and pack imlui ships (imlui::imlui's default: the object of
// imlui_skins_default, ahead of the libraries, which a single-pass linker needs); consumer_material chooses Material
// only and gets the pack "material" alone; consumer_fluent chooses Fluent only and gets the pack "fluent" alone, no
// Material Icons (imlui_set_skins). Each exits with 0 when it has the skins and packs it should. tests/package/run.cmake
// runs them.
import std;
import imlui;

int main() {
    std::vector<std::string_view> packs;
    for (const imlui::LinkedIconPack& pack : imlui::linkedIconPacks())
        packs.push_back(pack.name);
#if CONSUMER_MATERIAL_ONLY
    const bool ok = imlui::hasSkin("material") && !imlui::hasSkin("fluent") && imlui::linkedSkins().empty() &&
                    packs == std::vector<std::string_view>{"material"};
#elif CONSUMER_FLUENT_ONLY
    const bool ok = imlui::hasSkin("material") && imlui::hasSkin("fluent") && imlui::linkedSkins().size() == 1 &&
                    packs == std::vector<std::string_view>{"fluent"};
#else
    const bool ok = imlui::hasSkin("material") && imlui::hasSkin("fluent") && imlui::linkedSkins().size() == 1 &&
                    packs == std::vector<std::string_view>{"material", "fluent"};
#endif
    std::println("skins: {}, icon packs: {}{}", imlui::skinNames(), packs, ok ? "" : " (not the expected ones)");
    return ok ? 0 : 1;
}
