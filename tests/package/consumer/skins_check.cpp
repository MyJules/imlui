// The skins and icon packs a program links (cmake/ImluiSkins.cmake), as an app's build chooses them (imlui_set_skins):
// consumer_skins chooses Fluent and Material, Fluent first, so both are registered, Fluent is the default design and it
// links both packs; consumer_material chooses Material only and gets the pack "material" alone; consumer_fluent chooses
// Fluent only and gets Fluent alone, its design the default, with no Material design nor Material Icons;
// consumer_plain chooses the app's own skin (src/skin/, derived from MaterialSkin) alone, with Material's pack, and
// gets Material's files with it (Roboto: linkedBaseSkins()) but not its design. Each also loads its default design's
// text face from the linked skins' files and checks it is the design's font file (Roboto under Material and
// "plain", Selawik under Fluent), not ImGui's own default font. consumer_ui_tests takes the app's choice (`material
// fluent`, through imlui_add_ui_tests' APP): both, Material the default, both packs. consumer_no_skins chose `none`: no
// skin, no pack, no default design, no font to load. Each exits with 0 when all of that holds.
// tests/package/run.cmake runs them.
import std;
import imgui;
import imlui;

namespace {

/// Whether the default design's Regular face, loaded from the linked skins' files (mountLinkedSkins(), what
/// defaultConfig() adds to the library's), is `file` (its bytes' size: the atlas font made from that file), and not
/// ImGui's default font.
[[maybe_unused]] bool drawsWith(std::string_view file) { // unused by consumer_no_skins
    imlui::Resources resources;
    imlui::mountLinkedSkins(resources);
    const auto bytes = resources.read(std::string{"imlui:/fonts/"} + std::string{file});
    if (!bytes) {
        std::println("no imlui:/fonts/{} in the program's files", file);
        return false;
    }
    ImGui::CreateContext();
    imlui::resetFontLibrary(resources);
    imlui::useFontSet(imlui::designFonts(imlui::theme()));
    const ImFont* face = imlui::regularFace();
    const bool ok = face && face->Sources.Size > 0 && face->Sources[0]->FontDataSize == static_cast<int>(bytes->size());
    std::println("text face: {} ({} bytes; {} has {})", face ? face->GetDebugName() : "none",
                 face && face->Sources.Size > 0 ? face->Sources[0]->FontDataSize : 0, file, bytes->size());
    imlui::clearFontLibrary();
    ImGui::DestroyContext();
    return ok;
}

} // namespace

int main() {
    std::vector<std::string_view> packs;
    for (const imlui::LinkedIconPack& pack : imlui::linkedIconPacks())
        packs.push_back(pack.name);
    std::vector<std::string_view> linked;
    for (const imlui::LinkedSkin& skin : imlui::linkedSkins())
        linked.push_back(skin.name);
    const std::vector<std::string> skins = imlui::skinNames(); // registers them first (also done before main())
    const std::string_view design = imlui::theme().design;
#if CONSUMER_NO_SKINS
    // Nothing to draw with, so no face to load.
    const bool none = skins.empty() && linked.empty() && design.empty() && packs.empty() && !imlui::hasAnySkin();
    std::println("skins: none, icon packs: none{}", none ? "" : " (not the expected ones)");
    return none ? 0 : 1;
#else
#if CONSUMER_MATERIAL_ONLY || CONSUMER_PLAIN_ONLY || CONSUMER_APP_TESTS
    constexpr std::string_view face = "Roboto-Regular.ttf";
#else
    constexpr std::string_view face = "Selawik-Regular.ttf";
#endif
#if CONSUMER_APP_TESTS
    const bool ok = skins == std::vector<std::string>{"fluent", "material"} &&
                    linked == std::vector<std::string_view>{"material", "fluent"} && design == "material" &&
                    packs == std::vector<std::string_view>{"material", "fluent"};
#elif CONSUMER_MATERIAL_ONLY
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
    const bool drawn = drawsWith(face);
    return ok && drawn ? 0 : 1;
#endif
}
