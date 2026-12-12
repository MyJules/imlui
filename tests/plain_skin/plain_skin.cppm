// "plain": a skin written from scratch as far as the features know: declared without BASE (tests/CMakeLists.txt), so
// every feature draws it its neutral look (docs/extending.md, "Feature looks"), the look a skin from scratch gets.
// Its controls are Material's (PlainSkin derives from MaterialSkin, which an app's skin may do without naming it its
// BASE), drawn with a design of its own: a teal seed, rounder corners, taller controls. It records the button faces
// it draws (Skin::buttonFace()) and its text fields' error state, for the tests of the neutral looks' behaviour.
export module example.plain_skin;

import std;

import imgui;
import imlui;
import imlui.skin.material;

export namespace example {

/// The name `theme { design = "plain" }` selects.
inline constexpr std::string_view plainDesignName = "plain";

/// The plain skin: Material's controls, no feature looks.
class PlainSkin final : public imlui::MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return plainDesignName; }
    imlui::Color buttonFace(ImDrawList* dl, ImVec2 a, ImVec2 b, const ButtonFace& face) const override;
    imlui::TextFieldResult textField(const char* id, std::string& value,
                                     const imlui::TextFieldOptions& o) const override;

    /// The button faces drawn since the last clearFaces(), in order.
    static inline std::vector<ButtonFace> faces;
    static void clearFaces() { faces.clear(); }
    /// Whether each text field (by its ID) was last drawn in its error state.
    static inline std::map<std::string, bool> fieldErrors;
};

[[nodiscard]] imlui::Design plainDesign();
void registerPlainSkin();

/// The skin in a program's list of linked skins (imlui_skin(plain DIR plain_skin ...)).
inline constexpr imlui::LinkedSkin linkedPlainSkin{.name = plainDesignName, .add = &registerPlainSkin};

} // namespace example

module :private;

namespace example {

using namespace imlui;

Color PlainSkin::buttonFace(ImDrawList* dl, ImVec2 a, ImVec2 b, const ButtonFace& face) const {
    faces.push_back(face);
    return MaterialSkin::buttonFace(dl, a, b, face);
}

TextFieldResult PlainSkin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    fieldErrors[id] = o.error;
    return MaterialSkin::textField(id, value, o);
}

Design plainDesign() {
    Design d = material::design();
    d.both.seed = "#00796B";
    d.tokens = [](const Theme&) {
        SkinTokens k = material::tokens();
        k.controlRadius = 12.0f;
        k.overlayRadius = 20.0f;
        k.controlHeight = 36.0f;
        return k;
    };
    return d;
}

void registerPlainSkin() {
    registerSkin(std::string{plainDesignName}, plainDesign(), [] { return std::make_unique<PlainSkin>(); });
}

} // namespace example
