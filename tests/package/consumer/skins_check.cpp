// The skins a program links (cmake/ImluiSkins.cmake), as an app's build makes them: consumer_skins chooses none, so
// it links every skin imlui ships (imlui::imlui's default: the object of imlui_skins_default, ahead of the libraries,
// which a single-pass linker needs); consumer_material chooses Material only (imlui_set_skins). Each exits with 0 when
// it has the skins it should. tests/package/run.cmake runs both.
import std;
import imlui;

int main() {
#if CONSUMER_MATERIAL_ONLY
    const bool ok = imlui::hasSkin("material") && !imlui::hasSkin("fluent") && imlui::linkedSkins().empty();
#else
    const bool ok = imlui::hasSkin("material") && imlui::hasSkin("fluent") && imlui::linkedSkins().size() == 1;
#endif
    std::println("skins: {}{}", imlui::skinNames(), ok ? "" : " (not the expected ones)");
    return ok ? 0 : 1;
}
