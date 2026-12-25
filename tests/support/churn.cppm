// The randomized churn of the leak suite (tests/leak_churn_test.cpp, LeakRandomChurnTest) and of the `churn` fuzz
// target (tests/fuzz/churn.cpp): from a seed, or from a fuzzer's input bytes, a random UI script and a list of random
// actions on it, and execute() to run them in the headless harness. Test-only.
//
// The script (Program::setup()) is a tree of the element types a TypeRegistry holds, with random valid props: the
// types and their props come from the registry (readModel()), each prop's values from its LuaLS type (a boolean, a
// number, a string, a color, a name of an `---@alias`, a list), so a new element type or prop is churned without a
// change here. What the generator knows by name: which types are containers (their children are elements of any type),
// which are placed by dedicated code (`If`, `Loader`, `Repeater`, `ListView`, `TabBar`, the navigation, menus, dialogs,
// drawers, windows and the `DockSpace`), and a few props whose valid values a type can't tell (overrides()).
// Every other type is a leaf.
//
// The dynamic parts read a `state` (`s`): an `If`'s condition, a `Loader`'s page, a `Repeater`'s or `ListView`'s
// model (lists of integer keys), a dialog's `open`, props bound to it (a binding function or a `bind()`). An action
// (Action) is a few operations (Op): a Lua statement (a state write, a list edit, a prop set through an element's id,
// a theme switch to any registered design (skinNames()), a zoom, a snackbar, a dock layout reset, an element method,
// input injected through `ui.native`), then frames; or a window resize, typed text, time passing, a hot reload (some
// made to fail). The script defines `churn.reset()`, which puts the state, the props set through ids, the theme, the
// zoom and the input back where the script left them: the leak suite samples after it, so two samples compare the
// same UI.
//
// Everything is deterministic: the same seed (or bytes) gives the same script and actions. A Program can print a
// repro (reproText(): a Lua chunk returning the script and a cycle of actions), which parseRepro() reads back.
export module imlui.test.churn;

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.skin.registry;
import imlui.test.headless_frame;
import imlui.types.lua_types;
import imlui.types.registry;
import imlui.types.type_info;

export namespace imlui::test::churn {

/// The choices the generator makes: from a seed (splitmix64), or from a fuzzer's bytes (each choice reads one to four
/// bytes; zeros once they run out). A zero is always the simplest choice: the first option, "no" for chance().
class Random {
public:
    explicit Random(std::uint64_t seed) : m_state{seed} {}
    explicit Random(std::span<const std::uint8_t> bytes) : m_bytes{bytes}, m_fromBytes{true} {}

    /// A number in [0, n) (0 when n <= 1).
    std::uint32_t below(std::uint32_t n);
    /// True with `percent` percent probability.
    bool chance(int percent);
    /// An element of `items` (which mustn't be empty).
    template <class T>
    const T& pick(const std::vector<T>& items) {
        return items[below(static_cast<std::uint32_t>(items.size()))];
    }
    template <class T, std::size_t N>
    const T& pick(const std::array<T, N>& items) {
        return items[below(static_cast<std::uint32_t>(N))];
    }

private:
    std::uint64_t next();

    std::uint64_t m_state = 0;
    std::span<const std::uint8_t> m_bytes;
    std::size_t m_pos = 0;
    bool m_fromBytes = false;
};

/// What values a prop takes.
enum class Kind : std::uint8_t {
    Bool,
    Integer,
    Number,
    String,
    Color,
    Choice, ///< one of PropModel::choices (Lua literals)
    StringList,
    NumberList,
    Icon,
    IconList,
    Size,       ///< a size: fixed, fill, automatic
    Transition, ///< a `transition` table
    Motion,     ///< an `enter` / `exit` table
};

struct PropModel {
    std::string name{};
    Kind kind = Kind::Bool;
    std::vector<std::string> choices{}; ///< Kind::Choice: the values, as Lua literals
    bool valueOnly = false;             ///< a raw prop read as it is (RawRead::ValueOnly): never a binding
};

/// A method the actions call, with the values of its parameters (each a PropModel named after the parameter).
struct MethodModel {
    std::string name{};
    std::vector<PropModel> params{};
};

struct TypeModel {
    std::string name{};
    bool visual = true;
    bool declaresOnClicked = false;
    bool takesMenu = false; ///< a raw `menu` prop (Button, IconButton)
    std::vector<PropModel> props{};
    std::vector<std::string> signals{};
    std::vector<MethodModel> methods{}; ///< the methods whose parameters it can make values for
};

/// The element types the generator builds from.
struct Model {
    std::map<std::string, TypeModel, std::less<>> types;
    std::vector<std::string> leaves;     ///< types placed as leaves: every type not known as anything else
    std::vector<std::string> containers; ///< types whose children may be any element
    /// The designs a theme switch picks from: skinNames() when the model was read (the built-in skins, and those a
    /// test registered before it), sorted.
    std::vector<std::string> designs;
};

/// The model of every type `registry` holds (registerBuiltinTypes(), plus whatever else was registered), and the
/// designs registered by then (skinNames()).
Model readModel(const TypeRegistry& registry);

struct Node;
using NodePtr = std::unique_ptr<Node>;

/// A piece of a field's value: Lua text, or an element (rendered as its constructor call).
struct Part {
    std::string text{};
    NodePtr node{};
};

/// A field of an element's table: `key = <parts>` (positional when `key` is empty).
struct Field {
    std::string key{};
    std::vector<Part> parts{};
    bool removable = true; ///< the minimizer may drop it
};

/// An element of the script: `type { fields..., children... }`.
struct Node {
    std::string type{};
    std::vector<Field> fields{};
    std::vector<NodePtr> children{};

    [[nodiscard]] NodePtr clone() const;
    /// The constructor call, indented by `indent` levels.
    [[nodiscard]] std::string lua(int indent = 0) const;
    /// Elements in this tree (itself included).
    [[nodiscard]] int count() const;
};

struct Op {
    enum class Kind : std::uint8_t {
        Lua,        ///< run `text` (ui.env)
        Frames,     ///< render `a` frames
        Advance,    ///< `a` seconds pass without a frame
        Size,       ///< the window becomes `a` x `b` pixels
        Text,       ///< `text` typed (ImGui's input characters)
        Reload,     ///< a hot reload of the script
        ReloadFail, ///< a hot reload that fails: `a` 0, at the script's end; 1, at its start
        Sample,     ///< the leak suite's sample (churn.reset(), the idle stretch, the collections): a crash repro's
    };
    Kind kind = Kind::Frames;
    std::string text{};
    double a = 0.0;
    double b = 0.0;
};

/// One step of the churn: a few operations.
struct Action {
    std::vector<Op> ops{};
};

/// A state key of the script: its name and initial value (a Lua literal).
struct StateKey {
    std::string name{};
    std::string initial{};
};

/// A generated script.
struct Program {
    std::uint64_t seed = 0;
    std::vector<StateKey> state{};
    std::string theme{}; ///< the theme table it starts with (a Lua constructor)
    NodePtr root{};      ///< the ApplicationWindow

    [[nodiscard]] Program clone() const;
    /// The UI script: the helpers (`churn.*`), the state, the theme, `root`.
    [[nodiscard]] std::string setup() const;
};

struct Generated {
    Program program{};
    std::vector<Action> actions{};
};

/// A random script and `actionCount` random actions on it.
Generated generate(const Model& model, Random& random, int actionCount, std::uint64_t seed = 0);

/// `script` with an error: the failing reload of Op::ReloadFail (`where` 0: at the end, after the tree is built; 1:
/// at the start).
std::string failingScript(std::string_view script, int where);

/// One line describing `op` (the verbose log).
std::string describe(const Op& op);

/// Runs `op` on the harness `h` running `script`: `frame` renders a frame as the Engine does (the pending theme
/// applied first), `sample` runs an Op::Kind::Sample (unset: churn.reset() and a few frames). Returns what went wrong,
/// or "": a Lua error, raised or reported (luaui::errors(), which it clears), a reload that failed or a failing one
/// that didn't.
std::string execute(HeadlessFrame& h, const Op& op, const std::string& script, const std::function<void()>& frame,
                    const std::function<std::string()>& sample = {});

/// A repro: a Lua chunk returning `{ setup = <script>, cycle = { <action>, ... } }`, each action a list of ops
/// (`{ lua = "..." }`, `{ frames = n }`, `{ advance = s }`, `{ size = { w, h } }`, `{ text = "..." }`,
/// `{ reload = true }`, `{ reload = false, at = 0 }`, `{ sample = true }`), with `comment` as Lua comments on top. The
/// state keys and helpers nothing refers to are left out.
std::string reproText(const Program& program, const std::vector<Action>& cycle, std::string_view comment);

struct Repro {
    std::string setup{};
    std::vector<Action> cycle{};
};

/// Reads a repro (reproText()'s form) in a Lua state of its own; std::nullopt, with `error` set, when it doesn't read.
std::optional<Repro> parseRepro(std::string_view text, std::string& error);

} // namespace imlui::test::churn

module :private;

namespace imlui::test::churn {

// ------------------------------------------------------------------ Random

std::uint64_t Random::next() {
    std::uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

std::uint32_t Random::below(std::uint32_t n) {
    if (n <= 1) return 0;
    std::uint64_t r = 0;
    if (m_fromBytes) {
        const int bytes = n <= 256 ? 1 : n <= 65536 ? 2 : 4;
        for (int i = 0; i < bytes; ++i)
            r = (r << 8) | (m_pos < m_bytes.size() ? m_bytes[m_pos++] : 0u);
    } else {
        r = next();
    }
    return static_cast<std::uint32_t>(r % n);
}

bool Random::chance(int percent) {
    // 99 - below(100): a zero byte is "no".
    return 99 - static_cast<int>(below(100)) < percent;
}

// ------------------------------------------------------------------ the model

namespace {

/// The types placed by dedicated code, or never (the root, the app-wide snackbar, ImGui's demo window).
const std::set<std::string, std::less<>> specialTypes{
    "ApplicationWindow",
    "Window",
    "DockSpace",
    "Dialog",
    "Snackbar",
    "ImGuiDemo",
    "Repeater",
    "If",
    "Loader",
    "Responsive",
    "ListView",
    "TabBar",
    "Tab",
    "NavigationItem",
    "NavigationBar",
    "NavigationRail",
    "NavigationSuite",
    "ModalNavigationDrawer",
    "BottomSheet",
    "MenuBar",
    "Menu",
    "MenuItem",
};

/// The types whose children may be any element.
const std::set<std::string, std::less<>> containerTypes{
    "Column", "Row", "Card", "ScrollView", "Box", "Grid", "Section", "TreeNode", "TopAppBar",
};

/// Props whose valid values the type doesn't tell: "Type.prop" or "prop" -> the values (Lua literals); an empty list
/// leaves the prop out.
const std::map<std::string, std::vector<std::string>, std::less<>>& overrides() {
    static const std::map<std::string, std::vector<std::string>, std::less<>> table{
        // Never touched: they open a browser, name app-wide things, write files, or are the dock's.
        {"url", {}},
        {"persist", {}},
        {"layoutName", {}},
        {"DockSpace.name", {}},
        {"Window.dock", {}},
        {"Window.open", {}},
        {"Dialog.open", {}},
        {"ModalNavigationDrawer.open", {}},
        {"BottomSheet.open", {}},
        {"ApplicationWindow.imageCacheBudget", {}},
        {"ApplicationWindow.imageCacheIdleSeconds", {}},
        {"ApplicationWindow.imageAtlas", {}},
        {"ApplicationWindow.title", {}},
        {"ApplicationWindow.app", {}}, // read once, by the engine or the constructor
        {"ApplicationWindow.org", {}},
        {"ApplicationWindow.icon", {}},
        {"ApplicationWindow.renderer", {}},
        {"ApplicationWindow.viewports", {}},
        {"ApplicationWindow.docking", {}},
        {"DockSpace:saveLayout", {}}, // methods left out: they only read
        {"DockSpace:saveLayoutText", {}},
        {"Table.rows", {"{}", R"({ { "a", 1 } })", R"({ { "a", 1, true }, { "b", 2.5, false }, { "", -3, true } })"}},
        {"index", {"0", "1", "3", "1000"}},
        {"mode", {R"("beginning")", R"("center")", R"("end")", R"("contain")"}},
        {"DockSpace:loadLayout.layout",
         {R"("side")", R"({ split = "up", ratio = 0.4, "side", "main" })", R"("{ broken")"}},
        // Valid values only.
        {"source", {R"("imlui:/icon/icon.png")", R"("")"}},
        {"AudioPlayer.source", {R"("")"}}, // an image is no sound (a script error)
        {"Video.source", {R"("")"}},       // nor a video
        {"subtitles", {R"("")"}}, // no file of those among imlui's
        {"poster", {R"("imlui:/icon/icon.png")", R"("")"}},
        {"font", {R"("")", R"("regular")", R"("medium")"}},
        {"Text.format", {R"("plain")", R"("markdown")"}},
        {"Text.spans",
         {"{}", R"({ "a ", { "b", bold = true }, { " c", link = "x" } })",
          R"({ { "code", code = true }, { text = " big", size = 30, color = "primary", strikethrough = true } })"}},
        {"Label.format", {R"("plain")", R"("markdown")"}},
        {"Label.spans",
         {"{}", R"({ "a ", { "b", bold = true }, { " c", link = "x" } })",
          R"({ { "code", code = true }, { text = " big", size = 30, color = "primary", strikethrough = true } })"}},
        {"format", {R"("%.1f")", R"("%.0f")", R"("%.2f %%")"}},
        {"interval", {"50", "250", "1000"}},
        {"decimals", {"0", "1", "2"}},
        {"Grid.columns", {"1", "2", "3"}},
        {"cacheSize", {"8", "64", "256"}},
        {"options",
         {"{}", R"({ "a" })", R"({ "a", "b", "c" })",
          R"({ { "a", value = 1, icon = "home" }, { "b", value = 2.5 }, { "c", value = true }, "d" })"}},
        {"ComboBox.value", {R"("a")", R"("b")", "1", "true"}},
        {"SegmentedButton.value", {R"("a")", R"("b")", "1", "true"}},
        {"RadioGroup.value", {R"("a")", R"("b")", "1", "true"}},
        {"zoom", {"1", "1.5"}},
        {"minZoom", {"0.5", "1"}},
        {"maxZoom", {"2", "4"}},
        {"stepSize", {"0", "0.1", "1", "5"}},
        {"from", {"0", "-10"}},
        {"to", {"1", "100"}},
        {"rowHeight", {"24", "40"}},
        {"date", {R"("")", R"("2026-12-07")", R"("2024-02-29")"}},
        {"DatePicker.min", {R"("")", R"("2026-12-01")", R"("2027-01-31")"}},
        {"DatePicker.max", {R"("")", R"("2026-12-01")", R"("2027-01-31")"}},
        {"Calendar.min", {R"("")", R"("2026-12-01")", R"("2027-01-31")"}},
        {"Calendar.max", {R"("")", R"("2026-12-01")", R"("2027-01-31")"}},
        {"time", {R"("")", R"("09:30")", R"("23:59:59")"}},
        {"TimePicker.min", {R"("")", R"("09:30")", R"("23:59:59")"}},
        {"TimePicker.max", {R"("")", R"("09:30")", R"("23:59:59")"}},
        {"Window.x", {"0", "60", "300"}},
        {"Window.y", {"0", "60", "200"}},
        {"Window.width", {"0", "200", "400"}},
        {"Window.height", {"0", "150", "300"}},
        {"ModalNavigationDrawer.width", {"200", "360"}},
    };
    return table;
}

/// The literals of an `---@alias Name "a"|"b"` declaration.
std::vector<std::string> aliasChoices(std::string_view declaration) {
    std::vector<std::string> out;
    const auto at = declaration.find("---@alias ");
    if (at == std::string_view::npos) return out;
    std::string_view rest = declaration.substr(at);
    rest = rest.substr(0, rest.find('\n'));
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] != '"') continue;
        const auto end = rest.find('"', i + 1);
        if (end == std::string_view::npos) break;
        out.emplace_back(rest.substr(i, end - i + 1));
        i = end;
    }
    return out;
}

bool iconName(std::string_view prop) { return prop == "icon" || prop.ends_with("Icon") || prop == "checkedIcon"; }

/// The Kind of a prop from its LuaLS type, std::nullopt when the generator can't make its values.
std::optional<PropModel> classify(std::string_view type, std::string_view prop, std::string_view expr,
                                  const LuaTypes& types) {
    PropModel m{.name = std::string{prop}};
    const std::string qualified = std::string{type} + "." + std::string{prop};
    const auto& table = overrides();
    auto it = table.find(qualified);
    if (it == table.end()) it = table.find(prop);
    if (it != table.end()) {
        if (it->second.empty()) return std::nullopt;
        m.kind = Kind::Choice;
        m.choices = it->second;
        return m;
    }
    std::string_view e = LuaTypes::required(expr);
    if (e == "boolean") {
        m.kind = Kind::Bool;
    } else if (e == "integer") {
        m.kind = Kind::Integer;
    } else if (e == "number") {
        m.kind = Kind::Number;
    } else if (e == "string") {
        m.kind = iconName(prop) || (type == "Icon" && prop == "name") ? Kind::Icon : Kind::String;
    } else if (e == "Color") {
        m.kind = Kind::Color;
    } else if (e == "string[]") {
        m.kind = prop == "icons" ? Kind::IconList : Kind::StringList;
    } else if (e == "number[]") {
        m.kind = Kind::NumberList;
    } else if (const auto def = types.definitions().find(e); def != types.definitions().end()) {
        m.choices = aliasChoices(def->second);
        if (m.choices.empty()) return std::nullopt;
        m.kind = Kind::Choice;
    } else {
        return std::nullopt;
    }
    return m;
}

} // namespace

Model readModel(const TypeRegistry& registry) {
    Model model;
    model.designs = skinNames();
    LuaTypes types;
    // Twice, as the Lua definitions do: the aliases are declared by the first pass.
    for (int pass = 0; pass < 2; ++pass) {
        types.restart();
        model.types.clear();
        for (const std::string& name : registry.typeNames()) {
            const TypeInfo* info = registry.find(name);
            if (!info || !info->factory()) continue;
            TypeModel t{.name = name, .visual = info->visual(), .declaresOnClicked = info->declaresOnClicked()};
            for (const TypeInfo::Property& p : info->properties()) {
                if (!p.writable() || !p.luaType) continue;
                types.setFlow(LuaTypes::Flow::Input);
                if (auto m = classify(name, p.name, p.luaType(types), types)) t.props.push_back(std::move(*m));
            }
            for (const TypeInfo::RawProperty& r : info->rawProperties()) {
                if (r.name == "menu") t.takesMenu = true;
                if (r.name == "width" || r.name == "height") continue; // the common sizes
                types.setFlow(LuaTypes::Flow::Input);
                const std::string expr = r.luaType ? r.luaType(types) : r.luaTypeText;
                if (auto m = classify(name, r.name, expr, types)) {
                    m->valueOnly = r.read == RawRead::ValueOnly;
                    t.props.push_back(std::move(*m));
                }
            }
            t.signals = info->signals();
            for (const TypeInfo::Method& m : info->methods()) {
                MethodModel method{.name = m.name, .params = {}};
                bool known = !overrides().contains(name + ":" + m.name); // an override lists the methods left out
                for (const TypeInfo::Param& param : m.params) {
                    types.setFlow(LuaTypes::Flow::Input);
                    auto v =
                        param.type ? classify(name + ":" + m.name, param.name, param.type(types), types) : std::nullopt;
                    if (!v) known = false;
                    if (known) method.params.push_back(std::move(*v));
                }
                if (known) t.methods.push_back(std::move(method));
            }
            model.types.emplace(name, std::move(t));
        }
    }
    for (const auto& [name, t] : model.types) {
        if (specialTypes.contains(name)) continue;
        (containerTypes.contains(name) ? model.containers : model.leaves).push_back(name);
    }
    return model;
}

// ------------------------------------------------------------------ the tree

namespace {

/// The literal of a string (ASCII and UTF-8 text without quotes or backslashes).
std::string quote(std::string_view s) { return "\"" + std::string{s} + "\""; }

} // namespace

NodePtr Node::clone() const {
    auto n = std::make_unique<Node>();
    n->type = type;
    for (const Field& f : fields) {
        Field c{.key = f.key, .parts = {}, .removable = f.removable};
        for (const Part& p : f.parts)
            c.parts.push_back({.text = p.text, .node = p.node ? p.node->clone() : nullptr});
        n->fields.push_back(std::move(c));
    }
    for (const NodePtr& child : children)
        n->children.push_back(child->clone());
    return n;
}

std::string Node::lua(int indent) const {
    const std::string pad(static_cast<std::size_t>(indent + 1) * 4, ' ');
    std::string out = type + " {";
    bool first = true;
    const auto sep = [&] {
        out += first ? "\n" : ",\n";
        first = false;
        out += pad;
    };
    for (const Field& f : fields) {
        sep();
        if (!f.key.empty()) out += (LuaTypes::isIdentifier(f.key) ? f.key : "[" + quote(f.key) + "]") + " = ";
        for (const Part& p : f.parts)
            out += p.node ? p.node->lua(indent + 1) : p.text;
    }
    for (const NodePtr& c : children) {
        sep();
        out += c->lua(indent + 1);
    }
    if (!first) out += "\n" + std::string(static_cast<std::size_t>(indent) * 4, ' ');
    out += "}";
    return out;
}

int Node::count() const {
    int n = 1;
    for (const Field& f : fields)
        for (const Part& p : f.parts)
            if (p.node) n += p.node->count();
    for (const NodePtr& c : children)
        n += c->count();
    return n;
}

Program Program::clone() const {
    return Program{.seed = seed, .state = state, .theme = theme, .root = root ? root->clone() : nullptr};
}

namespace {

/// The helpers every script defines (the `churn` table).
constexpr std::string_view helpers =
    R"(churn = { hits = 0, next = 1000, orig = {}, fingers = {}, keys = {}, penNear = false }
function churn.hit() churn.hits = churn.hits + 1 end
-- A copy of list s[k] edited by `op` (`at` picks the place), written back: a Repeater's or ListView's model.
function churn.list(k, op, at)
    local old, new = s[k] or {}, {}
    for i, v in ipairs(old) do new[i] = v end
    local n = #new
    local i = n > 0 and ((at or 0) % n) + 1 or 1
    if op == "insert" then
        churn.next = churn.next + 1
        table.insert(new, math.min(i, n + 1), churn.next)
    elseif op == "append" then
        churn.next = churn.next + 1
        new[n + 1] = churn.next
    elseif op == "remove" then
        if n > 0 then table.remove(new, i) end
    elseif op == "move" then
        if n > 1 then local v = table.remove(new, i); table.insert(new, ((at or 0) * 7) % n + 1, v) end
    elseif op == "reverse" then
        for j = 1, n // 2 do new[j], new[n + 1 - j] = new[n + 1 - j], new[j] end
    elseif op == "clear" then
        new = {}
    elseif op == "fresh" then
        new = {}
        for j = 1, (at or 0) % 5 do churn.next = churn.next + 1; new[j] = churn.next end
    end
    s[k] = new
end
-- An item function for a Loader: the page `which()` picks (by its number), built again when it changes.
function churn.loader(which, pages)
    local key, item
    return function()
        local k = which()
        if k ~= key then key = k; item = pages[(k % #pages) + 1]() end
        return item
    end
end
-- Sets prop `p` of the element with id `id` (when it lives), remembering its value for churn.reset().
function churn.set(id, p, v)
    local e = _ENV[id]
    if type(e) ~= "table" then return end
    local o = churn.orig[id]
    if not o then o = {}; churn.orig[id] = o end
    if not o[p] then o[p] = { rawget(e, p) } end
    e[p] = v
end
-- Calls method `m` of the element with id `id` (when it lives).
function churn.call(id, m, ...)
    local e = _ENV[id]
    if type(e) == "table" then e[m](e, ...) end
end
function churn.mouse(x, y, down, wheel)
    ui.native.injectMouse(x, y, down, wheel)
end
function churn.key(name, down, ctrl, shift)
    churn.keys[name] = down or nil
    ui.native.injectKey(name, down, ctrl, shift)
end
function churn.touch(id, phase, x, y)
    if phase ~= "down" and not churn.fingers[id] then return end
    if phase == "down" and churn.fingers[id] then phase = "move" end
    churn.fingers[id] = (phase == "down" or phase == "move") or nil
    ui.native.injectTouch(id, phase, x, y)
end
function churn.pen(x, y, down)
    churn.penNear = true
    ui.native.injectPen(x, y, { down = down, pressure = down and 0.6 or 0 })
end
-- Everything back where the script left it: the state, the props set through ids, the theme, the zoom, the input.
function churn.reset()
    for k, v in pairs(churn.init()) do s[k] = v end
    for id, props in pairs(churn.orig) do
        local e = _ENV[id]
        if type(e) == "table" then for p, v in pairs(props) do e[p] = v[1] end end
    end
    churn.orig = {}
    theme(churn.theme())
    window.zoom = 1
    for name in pairs(churn.keys) do ui.native.injectKey(name, false) end
    churn.keys = {}
    for id in pairs(churn.fingers) do ui.native.injectTouch(id, "cancel", -50, -50) end
    churn.fingers = {}
    if churn.penNear then ui.native.injectPen(-50, -50, { proximity = false }); churn.penNear = false end
    ui.native.injectMouse(-50, -50, false)
end
)";

Field textField(std::string key, std::string text, bool removable = true) {
    Field f{.key = std::move(key), .parts = {}, .removable = removable};
    f.parts.push_back(Part{.text = std::move(text), .node = nullptr});
    return f;
}

Field nodeField(std::string key, NodePtr node, bool removable = true) {
    Field f{.key = std::move(key), .parts = {}, .removable = removable};
    f.parts.push_back(Part{.text = {}, .node = std::move(node)});
    return f;
}

/// Sets field `f.key` of `n`: replaces the one it has (a random prop of the same name), else adds it.
void put(Node& n, Field f) {
    const auto it = std::ranges::find(n.fields, f.key, &Field::key);
    if (it != n.fields.end())
        *it = std::move(f);
    else
        n.fields.push_back(std::move(f));
}

constexpr std::array strings{
    "\"\"", "\"a\"", "\"Hello\"", "\"A longer text that may wrap somewhere\"", "\"Ünïcødé ✓ 中文\"", "\"x\\ny\""};
constexpr std::array colors{"\"primary\"", "\"secondary\"", "\"error\"",        "\"surfaceVariant\"",
                            "\"#336699\"", "\"#FF000080\"", "\"onSurface/0.5\""};
constexpr std::array icons{"\"home\"", "\"add\"", "\"settings\"", "\"delete\"", "\"menu\"", "\"\""};
constexpr std::array numbers{"0", "0.25", "0.5", "1", "4", "12", "40", "100"};
constexpr std::array integers{"0", "1", "2", "3", "5"};
constexpr std::array sizes{R"("fill")", "0", "24", "80", "200"};
constexpr std::array transitions{"{ default = 150 }", "{ opacity = 100, scale = { spring = true } }",
                                 R"({ default = { duration = 300, easing = "outBack" } })",
                                 "{ default = { stiffness = 300, damping = 0.6 } }", "{ offsetY = 80, width = 120 }"};
constexpr std::array motions{"{ opacity = 0 }", "{ opacity = 0, offsetY = 12 }", "{ scale = 0.8 }",
                             "{ offsetX = -16, opacity = 0.2 }"};
constexpr std::array stringLists{"{}", R"({ "a" })", R"({ "a", "b", "c" })"};
constexpr std::array iconLists{"{}", R"({ "home" })", R"({ "home", "add", "menu" })"};
constexpr std::array numberLists{"{}", "{ 1 }", "{ 3, 1, 4, 1, 5, 9 }"};

/// The visual props every visual element takes (the renderer's), as PropModels.
const std::vector<PropModel>& commonProps() {
    static const std::vector<PropModel> props{
        {"visible", Kind::Bool, {}},
        {"enabled", Kind::Bool, {}},
        {"tooltip", Kind::String, {}},
        {"opacity", Kind::Choice, {"0", "0.5", "1"}},
        {"offsetX", Kind::Choice, {"0", "8", "-20"}},
        {"offsetY", Kind::Choice, {"0", "6", "30"}},
        {"scale", Kind::Choice, {"1", "0.5", "1.5", "0"}},
        {"width", Kind::Size, {}},
        {"height", Kind::Size, {}},
        {"transition", Kind::Transition, {}},
        {"enter", Kind::Motion, {}},
        {"exit", Kind::Motion, {}},
    };
    return props;
}

struct IdTarget {
    std::string id;
    std::vector<PropModel> props;
    std::vector<MethodModel> methods;
};

/// A state key the actions write.
struct StateTarget {
    std::string name;
    PropModel value;
    bool list = false;    ///< a model: edited with churn.list
    bool counter = false; ///< a Loader's page: incremented
};

class Generator {
public:
    Generator(const Model& model, Random& random) : m_model{model}, m_r{random} {}

    Generated run(int actionCount, std::uint64_t seed);

private:
    struct Ctx {
        bool builder = false; ///< inside a function body (a page, a delegate): no ids
        int depth = 0;
    };

    std::string value(const PropModel& p);
    std::string stateKey(std::string_view prefix, const PropModel& value, bool list = false, bool counter = false,
                         std::string initial = {});
    void addProp(Node& n, const PropModel& p);
    void addHandlers(Node& n, const TypeModel& t);
    void addId(Node& n, const TypeModel* t, const Ctx& ctx);
    NodePtr element(const Ctx& ctx);
    NodePtr leaf(const std::string& type, const Ctx& ctx);
    NodePtr container(const std::string& type, const Ctx& ctx);
    void children(Node& n, const Ctx& ctx, int min, int max);
    NodePtr menu(const Ctx& ctx, int depth);
    NodePtr ifNode(const Ctx& ctx);
    NodePtr loader(const Ctx& ctx);
    NodePtr repeater(const Ctx& ctx, bool listView);
    NodePtr tabBar(const Ctx& ctx);
    NodePtr navigation(const Ctx& ctx);
    NodePtr dialog(const Ctx& ctx, bool drawer);
    NodePtr responsive(const Ctx& ctx);
    NodePtr navigationItem(const Ctx& ctx);
    NodePtr root();
    Action action();
    void input(Action& a);
    std::string theme();

    const TypeModel* type(std::string_view name) const {
        const auto it = m_model.types.find(name);
        return it == m_model.types.end() ? nullptr : &it->second;
    }

    const Model& m_model;
    Random& m_r;
    Program m_program;
    std::vector<StateTarget> m_targets;
    std::vector<IdTarget> m_ids;
    int m_nextKey = 0;
    int m_nextId = 0;
    int m_budget = 0;       ///< elements left to place
    bool m_docking = false; ///< the script has a DockSpace (id `ds`)
    bool m_windows = false; ///< the script has the Repeater of windows (`s.wins`)
};

std::string Generator::value(const PropModel& p) {
    switch (p.kind) {
    case Kind::Bool: return m_r.chance(50) ? "true" : "false";
    case Kind::Integer: return m_r.pick(integers);
    case Kind::Number: return m_r.pick(numbers);
    case Kind::String: return m_r.pick(strings);
    case Kind::Color: return m_r.pick(colors);
    case Kind::Choice: return m_r.pick(p.choices);
    case Kind::StringList: return m_r.pick(stringLists);
    case Kind::NumberList: return m_r.pick(numberLists);
    case Kind::Icon: return m_r.pick(icons);
    case Kind::IconList: return m_r.pick(iconLists);
    case Kind::Size: return m_r.pick(sizes);
    case Kind::Transition: return m_r.pick(transitions);
    case Kind::Motion: return m_r.pick(motions);
    }
    return "nil";
}

std::string Generator::stateKey(std::string_view prefix, const PropModel& valueModel, bool list, bool counter,
                                std::string initial) {
    std::string name = std::string{prefix} + std::to_string(++m_nextKey);
    if (initial.empty()) initial = value(valueModel);
    m_program.state.push_back({.name = name, .initial = std::move(initial)});
    m_targets.push_back({.name = name, .value = valueModel, .list = list, .counter = counter});
    return name;
}

void Generator::addProp(Node& n, const PropModel& p) {
    const int form = static_cast<int>(m_r.below(10));
    if (form < 5 || p.valueOnly || p.kind == Kind::Transition || p.kind == Kind::Motion) {
        n.fields.push_back(textField(p.name, value(p)));
    } else if (form < 8) {
        const std::string k = stateKey("p", p);
        n.fields.push_back(textField(p.name, "function() return s." + k + " end"));
    } else {
        const std::string k = stateKey("p", p);
        n.fields.push_back(textField(p.name, "bind(s, " + quote(k) + ")"));
    }
}

void Generator::addHandlers(Node& n, const TypeModel& t) {
    for (const std::string& signal : t.signals)
        if (m_r.chance(15)) n.fields.push_back(textField(signal, "churn.hit"));
    if (!t.visual) return;
    if (!t.declaresOnClicked && m_r.chance(8)) n.fields.push_back(textField("onClicked", "churn.hit"));
    if (m_r.chance(6)) n.fields.push_back(textField("hovered", "false"));
    if (m_r.chance(6)) n.fields.push_back(textField("pressed", "false"));
    if (m_r.chance(4)) n.fields.push_back(textField("onHoveredChanged", "churn.hit"));
    if (m_r.chance(4)) n.fields.push_back(textField("onPressedChanged", "churn.hit"));
}

void Generator::addId(Node& n, const TypeModel* t, const Ctx& ctx) {
    if (ctx.builder || !m_r.chance(35)) return;
    IdTarget target{.id = "e" + std::to_string(++m_nextId), .props = {}, .methods = {}};
    if (t) {
        target.props = t->props;
        target.methods = t->methods;
        if (t->visual)
            for (const PropModel& p : commonProps())
                target.props.push_back(p);
    }
    n.fields.insert(n.fields.begin(), textField("id", quote(target.id), false));
    m_ids.push_back(std::move(target));
}

NodePtr Generator::leaf(const std::string& typeName, const Ctx& ctx) {
    auto n = std::make_unique<Node>();
    n->type = typeName;
    --m_budget;
    const TypeModel* t = type(typeName);
    if (!t) return n;
    for (const PropModel& p : t->props)
        if (m_r.chance(30)) addProp(*n, p);
    if (t->visual) {
        for (const PropModel& p : commonProps())
            if (m_r.chance(p.name == "visible" ? 10 : 5)) addProp(*n, p);
    }
    addHandlers(*n, *t);
    if (t->takesMenu && m_r.chance(20)) n->fields.push_back(nodeField("menu", menu(ctx, 0)));
    addId(*n, t, ctx);
    return n;
}

void Generator::children(Node& n, const Ctx& ctx, int min, int max) {
    const int count = min + static_cast<int>(m_r.below(static_cast<std::uint32_t>(max - min + 1)));
    const Ctx inner{.builder = ctx.builder, .depth = ctx.depth + 1};
    for (int i = 0; i < count && m_budget > 0; ++i)
        n.children.push_back(element(inner));
}

NodePtr Generator::container(const std::string& typeName, const Ctx& ctx) {
    auto n = leaf(typeName, ctx);
    if (typeName == "ScrollView" && !std::ranges::any_of(n->fields, [](const Field& f) { return f.key == "height"; }))
        put(*n, textField("height", "120"));
    children(*n, ctx, 1, 4);
    return n;
}

NodePtr Generator::menu(const Ctx& ctx, int depth) {
    auto n = std::make_unique<Node>();
    n->type = "Menu";
    if (const TypeModel* t = type("Menu"))
        for (const PropModel& p : t->props)
            if (m_r.chance(60)) addProp(*n, p);
    const int items = 1 + static_cast<int>(m_r.below(4));
    for (int i = 0; i < items; ++i) {
        if (depth < 1 && m_r.chance(15)) {
            n->children.push_back(menu(ctx, depth + 1));
        } else if (m_r.chance(15)) {
            n->children.push_back(leaf("Divider", Ctx{.builder = true, .depth = ctx.depth}));
        } else {
            n->children.push_back(leaf("MenuItem", Ctx{.builder = true, .depth = ctx.depth}));
        }
    }
    return n;
}

NodePtr Generator::ifNode(const Ctx& ctx) {
    auto n = std::make_unique<Node>();
    n->type = "If";
    const std::string k = stateKey("c", PropModel{.name = "", .kind = Kind::Bool, .choices = {}});
    n->fields.push_back(textField("condition", "function() return s." + k + " end", false));
    if (m_r.chance(25)) n->fields.push_back(textField("enter", m_r.pick(motions)));
    if (m_r.chance(25)) n->fields.push_back(textField("exit", m_r.pick(motions)));
    children(*n, ctx, 1, 2);
    if (m_r.chance(30) && m_budget > 0)
        n->fields.push_back(nodeField("otherwise", element(Ctx{.builder = ctx.builder, .depth = ctx.depth + 1})));
    return n;
}

NodePtr Generator::loader(const Ctx& ctx) {
    auto n = std::make_unique<Node>();
    n->type = "Loader";
    const Ctx page{.builder = true, .depth = ctx.depth + 1};
    if (m_r.chance(15)) { // a new page on every call: never the same element twice
        Field item{.key = "item", .parts = {}, .removable = false};
        item.parts.push_back({.text = "function() return ", .node = nullptr});
        item.parts.push_back({.text = {}, .node = element(page)});
        item.parts.push_back({.text = " end", .node = nullptr});
        n->fields.push_back(std::move(item));
        return n;
    }
    const std::string k = stateKey("l", PropModel{.name = "", .kind = Kind::Integer, .choices = {}}, false, true);
    Field item{.key = "item", .parts = {}, .removable = false};
    item.parts.push_back(
        {.text = "churn.loader(function() return s." + k + " end, { function() return ", .node = nullptr});
    const int pages = 1 + static_cast<int>(m_r.below(3));
    for (int i = 0; i < pages; ++i) {
        if (i > 0) item.parts.push_back({.text = " end, function() return ", .node = nullptr});
        item.parts.push_back({.text = {}, .node = element(page)});
    }
    item.parts.push_back({.text = " end })", .node = nullptr});
    n->fields.push_back(std::move(item));
    if (m_r.chance(20)) n->fields.push_back(textField("exit", m_r.pick(motions)));
    if (m_r.chance(20)) n->fields.push_back(textField("enter", m_r.pick(motions)));
    return n;
}

NodePtr Generator::repeater(const Ctx& ctx, bool listView) {
    auto n = std::make_unique<Node>();
    n->type = listView ? "ListView" : "Repeater";
    std::string initial = "{";
    const int count = static_cast<int>(m_r.below(listView ? 30 : 5));
    for (int i = 1; i <= count; ++i)
        initial += (i > 1 ? ", " : " ") + std::to_string(i);
    initial += count ? " }" : "}";
    const std::string k =
        stateKey("m", PropModel{.name = "", .kind = Kind::Integer, .choices = {}}, true, false, initial);
    n->fields.push_back(
        textField("model", m_r.chance(70) ? "function() return s." + k + " end" : "bind(s, " + quote(k) + ")", false));
    if (m_r.chance(50)) n->fields.push_back(textField("key", "function(it) return it end"));
    if (listView) {
        n->fields.push_back(textField("height", m_r.pick(std::array{"120", "200", R"("fill")"})));
        if (const TypeModel* t = type("ListView"))
            for (const PropModel& p : t->props)
                if (m_r.chance(10)) addProp(*n, p);
        addId(*n, type("ListView"), ctx);
    } else {
        if (m_r.chance(20)) n->fields.push_back(textField("enter", m_r.pick(motions)));
        if (m_r.chance(20)) n->fields.push_back(textField("exit", m_r.pick(motions)));
    }
    Field delegate{.key = "delegate", .parts = {}, .removable = false};
    delegate.parts.push_back({.text = "function(it) return ", .node = nullptr});
    delegate.parts.push_back({.text = {}, .node = element(Ctx{.builder = true, .depth = ctx.depth + 1})});
    delegate.parts.push_back({.text = " end", .node = nullptr});
    n->fields.push_back(std::move(delegate));
    return n;
}

NodePtr Generator::tabBar(const Ctx& ctx) {
    auto n = leaf("TabBar", ctx);
    const std::string k = stateKey("t", PropModel{.name = "", .kind = Kind::Choice, .choices = {"1", "2", "3"}});
    put(*n, textField("currentIndex", "bind(s, " + quote(k) + ")"));
    const int tabs = 1 + static_cast<int>(m_r.below(3));
    for (int i = 0; i < tabs && m_budget > 0; ++i) {
        auto tab = leaf("Tab", ctx);
        children(*tab, ctx, 1, 2);
        n->children.push_back(std::move(tab));
    }
    return n;
}

NodePtr Generator::navigationItem(const Ctx& ctx) {
    return leaf("NavigationItem", Ctx{.builder = true, .depth = ctx.depth});
}

NodePtr Generator::navigation(const Ctx& ctx) {
    static constexpr std::array<const char*, 3> kinds{"NavigationBar", "NavigationRail", "NavigationSuite"};
    auto n = leaf(m_r.pick(kinds), ctx);
    if (n->type != "NavigationBar") {
        put(*n, textField("height", "240"));
        if (m_r.chance(30))
            n->fields.push_back(nodeField("header", leaf("IconButton", Ctx{.builder = true, .depth = ctx.depth})));
    }
    if (n->type == "NavigationSuite") {
        // Its page: any element, in what the navigation leaves.
        const Ctx inner{.builder = ctx.builder, .depth = ctx.depth + 1};
        if (m_budget > 0) n->fields.push_back(nodeField("content", element(inner)));
    }
    const int items = 1 + static_cast<int>(m_r.below(4));
    for (int i = 0; i < items; ++i)
        n->children.push_back(navigationItem(ctx));
    return n;
}

NodePtr Generator::dialog(const Ctx& ctx, bool drawer) {
    // Not a drawer: a Dialog, or now and then a BottomSheet (the same shape: `open` and children).
    auto n = leaf(drawer ? "ModalNavigationDrawer" : (m_r.chance(30) ? "BottomSheet" : "Dialog"), ctx);
    const std::string k =
        stateKey("d", PropModel{.name = "", .kind = Kind::Bool, .choices = {}}, false, false, "false");
    put(*n, textField("open", "bind(s, " + quote(k) + ")"));
    if (drawer) {
        const int items = 1 + static_cast<int>(m_r.below(3));
        for (int i = 0; i < items; ++i)
            n->children.push_back(navigationItem(ctx));
        if (m_r.chance(30)) children(*n, ctx, 1, 1);
    } else {
        children(*n, ctx, 1, 3);
    }
    return n;
}

NodePtr Generator::responsive(const Ctx& ctx) {
    auto n = std::make_unique<Node>();
    n->type = "Responsive";
    const Ctx inner{.builder = ctx.builder, .depth = ctx.depth + 1};
    for (const char* cls : {"compact", "medium", "expanded"})
        if (m_r.chance(60) && m_budget > 0) n->fields.push_back(nodeField(cls, element(inner)));
    return n;
}

NodePtr Generator::element(const Ctx& ctx) {
    if (m_budget <= 0 || ctx.depth >= 5 || m_model.leaves.empty()) {
        return leaf(m_model.leaves.empty() ? std::string{"Column"} : m_r.pick(m_model.leaves), ctx);
    }
    // Option 0 (a leaf) is a zero byte's: a fuzzer's input that runs out ends the tree.
    const std::uint32_t c = m_r.below(100);
    if (c < 44) return leaf(m_r.pick(m_model.leaves), ctx);
    if (c < 66 && !m_model.containers.empty()) return container(m_r.pick(m_model.containers), ctx);
    if (c < 73) return ifNode(ctx);
    if (c < 79) return loader(ctx);
    if (c < 85) return repeater(ctx, false);
    if (c < 88) return repeater(ctx, true);
    if (c < 91) return tabBar(ctx);
    if (c < 94) return navigation(ctx);
    if (c < 97) return dialog(ctx, false);
    if (c < 98) return dialog(ctx, true);
    return responsive(ctx);
}

NodePtr Generator::root() {
    auto n = std::make_unique<Node>();
    n->type = "ApplicationWindow";
    const Ctx top{.builder = false, .depth = 0};
    m_docking = m_r.chance(50);
    if (m_docking) n->fields.push_back(textField("docking", "true", false));
    if (const TypeModel* t = type("ApplicationWindow"))
        for (const PropModel& p : t->props)
            if (m_r.chance(20)) addProp(*n, p);
    if (m_r.chance(30)) {
        auto bar = std::make_unique<Node>();
        bar->type = "MenuBar";
        const int menus = 1 + static_cast<int>(m_r.below(2));
        for (int i = 0; i < menus; ++i)
            bar->children.push_back(menu(top, 0));
        n->fields.push_back(nodeField("menuBar", std::move(bar)));
    }
    const int count = 1 + static_cast<int>(m_r.below(4));
    for (int i = 0; i < count && m_budget > 0; ++i)
        n->children.push_back(element(Ctx{.builder = false, .depth = 1}));
    if (m_docking) {
        auto ds = std::make_unique<Node>();
        ds->type = "DockSpace";
        ds->fields.push_back(textField("id", "\"ds\"", false));
        ds->fields.push_back(textField("name", "\"dsmain\"", false));
        ds->fields.push_back(textField(
            "layout", R"({ split = "left", ratio = 0.3, "side", { split = "down", ratio = 0.5, "main", "bottom" } })"));
        if (const TypeModel* t = type("DockSpace"))
            for (const PropModel& p : t->props)
                if (m_r.chance(20)) addProp(*ds, p);
        n->children.push_back(std::move(ds));
    }
    if (m_r.chance(70)) {
        m_windows = true;
        const PropModel dock{
            .name = "", .kind = Kind::Choice, .choices = {"\"side\"", "\"main\"", "\"bottom\"", "\"dsmain\"", "nil"}};
        for (int i = 0; i < 3; ++i) {
            const std::string name = "wd" + std::to_string(i);
            m_program.state.push_back({.name = name, .initial = m_docking ? value(dock) : "nil"});
            if (m_docking) m_targets.push_back({.name = name, .value = dock, .list = false, .counter = false});
        }
        m_program.state.push_back({.name = "wins", .initial = "{ 1, 2 }"});
        m_targets.push_back({.name = "wins", .value = PropModel{}, .list = true, .counter = false});
        auto rep = std::make_unique<Node>();
        rep->type = "Repeater";
        rep->fields.push_back(textField("model", "function() return s.wins end", false));
        rep->fields.push_back(textField("key", "function(n) return n end"));
        auto window = leaf("Window", Ctx{.builder = true, .depth = 1});
        put(*window, textField("title", "\"w\" .. n", false));
        put(*window, textField("dock", "function() return s[\"wd\" .. (n % 3)] end"));
        if (m_r.chance(50)) put(*window, textField("open", "true"));
        children(*window, Ctx{.builder = true, .depth = 1}, 1, 2);
        Field delegate{.key = "delegate", .parts = {}, .removable = false};
        delegate.parts.push_back({.text = "function(n) return ", .node = nullptr});
        delegate.parts.push_back({.text = {}, .node = std::move(window)});
        delegate.parts.push_back({.text = " end", .node = nullptr});
        rep->fields.push_back(std::move(delegate));
        n->children.push_back(std::move(rep));
    }
    if (m_r.chance(40)) { // a static window
        auto window = leaf("Window", top);
        put(*window, textField("title", "\"static\""));
        const std::string k =
            stateKey("d", PropModel{.name = "", .kind = Kind::Bool, .choices = {}}, false, false, "true");
        put(*window, textField("open", "bind(s, " + quote(k) + ")"));
        children(*window, top, 1, 2);
        n->children.push_back(std::move(window));
    }
    return n;
}

std::string Generator::theme() {
    static constexpr std::array seeds{"\"#6750A4\"", "\"#336699\"", "\"#AA2200\"", "\"#00AA88\""};
    static constexpr std::array scales{"1", "0.85", "1.25"};
    // Any registered design (a model read without one: Material).
    const std::string design = m_model.designs.empty() ? std::string{"material"} : m_r.pick(m_model.designs);
    std::string t = "{ design = " + quote(design) + ", dark = " + (m_r.chance(50) ? "true" : "false");
    if (m_r.chance(50)) t += std::string{", seed = "} + m_r.pick(seeds);
    if (m_r.chance(30)) t += std::string{", fontScale = "} + m_r.pick(scales);
    if (m_r.chance(30)) t += ", tokens = { controlRadius = " + std::to_string(m_r.below(9)) + " }";
    return t + " }";
}

void Generator::input(Action& a) {
    const auto x = [&] { return std::to_string(m_r.below(800)); };
    const auto y = [&] { return std::to_string(m_r.below(600)); };
    const auto lua = [&](std::string text) { a.ops.push_back({.kind = Op::Kind::Lua, .text = std::move(text)}); };
    const auto frames = [&](int n) {
        a.ops.push_back({.kind = Op::Kind::Frames, .text = {}, .a = static_cast<double>(n)});
    };
    static constexpr std::array keys{"Tab", "Enter", "Escape",    "Space",  "Down", "Up",  "Left",    "Right",
                                     "A",   "Z",     "Backspace", "Delete", "Home", "End", "PageDown"};
    switch (m_r.below(9)) {
    case 0: lua("churn.mouse(" + x() + ", " + y() + ")"); break;
    case 1: { // a click
        const std::string at = x() + ", " + y();
        lua("churn.mouse(" + at + ")");
        frames(1);
        lua("churn.mouse(" + at + ", true)");
        frames(1);
        lua("churn.mouse(" + at + ", false)");
        break;
    }
    case 2: { // a drag
        lua("churn.mouse(" + x() + ", " + y() + ", true)");
        frames(1);
        lua("churn.mouse(" + x() + ", " + y() + ")");
        frames(1);
        lua("churn.mouse(" + x() + ", " + y() + ", false)");
        break;
    }
    case 3:
        lua("churn.mouse(" + x() + ", " + y() + ", nil, " + std::to_string(static_cast<int>(m_r.below(7)) - 3) + ")");
        break;
    case 4: { // a key
        const std::string key = quote(m_r.pick(keys));
        const bool ctrl = m_r.chance(10);
        const bool shift = m_r.chance(15);
        lua("churn.key(" + key + ", true" + (ctrl ? ", true" : ", false") + (shift ? ", true)" : ", false)"));
        if (m_r.chance(80)) {
            frames(1);
            lua("churn.key(" + key + ", false)");
        }
        break;
    }
    case 5: { // text typed
        static constexpr std::array texts{"a", "hello", "12.5", "Ünï", "x y z"};
        a.ops.push_back({.kind = Op::Kind::Text, .text = m_r.pick(texts)});
        break;
    }
    case 6: { // a finger: down, moves, up (or left down)
        const std::string id = std::to_string(1 + m_r.below(2));
        lua("churn.touch(" + id + ", \"down\", " + x() + ", " + y() + ")");
        const int moves = static_cast<int>(m_r.below(4));
        for (int i = 0; i < moves; ++i) {
            frames(1);
            lua("churn.touch(" + id + ", \"move\", " + x() + ", " + y() + ")");
        }
        if (m_r.chance(80)) {
            frames(1);
            lua("churn.touch(" + id + ", \"up\", " + x() + ", " + y() + ")");
        }
        break;
    }
    case 7: { // the pen
        lua("churn.pen(" + x() + ", " + y() + ", true)");
        frames(1);
        lua("churn.pen(" + x() + ", " + y() + ", false)");
        break;
    }
    default: { // a press on something that then changes (or dies), then the release
        const std::string at = x() + ", " + y();
        lua("churn.mouse(" + at + ")");
        frames(1);
        lua("churn.mouse(" + at + ", true)");
        frames(1);
        Action inner = action();
        for (Op& op : inner.ops)
            a.ops.push_back(std::move(op));
        lua("churn.mouse(" + at + ", false)");
        break;
    }
    }
}

Action Generator::action() {
    Action a;
    const auto lua = [&](std::string text) { a.ops.push_back({.kind = Op::Kind::Lua, .text = std::move(text)}); };
    const std::uint32_t c = m_r.below(100);
    if (c < 30) {
        input(a);
    } else if (c < 58 && !m_targets.empty()) { // a state write
        const StateTarget& t = m_r.pick(m_targets);
        if (t.list) {
            static constexpr std::array ops{"insert", "append", "remove", "move", "reverse", "clear", "fresh", "same"};
            lua("churn.list(" + quote(t.name) + ", " + quote(m_r.pick(ops)) + ", " + std::to_string(m_r.below(10)) +
                ")");
        } else if (t.counter) {
            lua(m_r.chance(70) ? "s." + t.name + " = s." + t.name + " + 1"
                               : "s." + t.name + " = " + std::to_string(m_r.below(4)));
        } else {
            lua("s." + t.name + " = " + value(t.value));
        }
    } else if (c < 72 && !m_ids.empty()) { // a prop set through an id
        const IdTarget& t = m_r.pick(m_ids);
        if (!t.methods.empty() && m_r.chance(12)) {
            const MethodModel& m = m_r.pick(t.methods);
            std::string call = "churn.call(" + quote(t.id) + ", " + quote(m.name);
            for (const PropModel& param : m.params)
                call += ", " + value(param);
            lua(call + ")");
        } else if (!t.props.empty()) {
            const PropModel& p = m_r.pick(t.props);
            lua("churn.set(" + quote(t.id) + ", " + quote(p.name) + ", " + (m_r.chance(15) ? "nil" : value(p)) + ")");
        }
    } else if (c < 76) {
        lua("theme(" + theme() + ")");
    } else if (c < 79) {
        static constexpr std::array zooms{"0.5", "0.8", "1", "1.25", "2"};
        lua(std::string{"window.zoom = "} + m_r.pick(zooms));
    } else if (c < 82) {
        static constexpr std::array widths{320.0, 640.0, 800.0, 1280.0};
        static constexpr std::array heights{240.0, 480.0, 600.0, 900.0};
        a.ops.push_back({.kind = Op::Kind::Size, .text = {}, .a = m_r.pick(widths), .b = m_r.pick(heights)});
    } else if (c < 85) {
        lua("snackbar(" + std::string{m_r.pick(strings)} + ", { action = " + (m_r.chance(50) ? "\"Undo\"" : "\"\"") +
            ", closable = " + (m_r.chance(50) ? "true" : "false") +
            ", duration = " + (m_r.chance(50) ? "500" : "4000") + ", onAction = churn.hit })");
    } else if (c < 88 && m_docking) {
        if (m_r.chance(50))
            lua("churn.call(\"ds\", \"resetLayout\")");
        else
            lua("if ds then local t = ds:saveLayoutText(); if t then ds:loadLayout(t) end end");
    } else if (c < 91) {
        switch (m_r.below(4)) {
        case 0: lua("setTimeout(churn.hit, " + std::to_string(m_r.below(3) * 100) + ")"); break;
        case 1: lua("sleep(" + std::to_string(m_r.below(3) * 100) + "):next(churn.hit)"); break;
        case 2: lua("local stop = onFrame(churn.hit); setTimeout(stop, 50)"); break;
        default: lua("local stop = watch(s, \"*\", churn.hit); setTimeout(stop, 100)"); break;
        }
    } else if (c < 97) {
        static constexpr std::array idle{0.1, 0.5, 2.0, 5.0};
        a.ops.push_back({.kind = Op::Kind::Advance, .text = {}, .a = m_r.pick(idle)});
    } else if (m_r.chance(60)) {
        a.ops.push_back({.kind = Op::Kind::Reload});
    } else {
        a.ops.push_back({.kind = Op::Kind::ReloadFail, .text = {}, .a = static_cast<double>(m_r.below(2))});
    }
    a.ops.push_back({.kind = Op::Kind::Frames, .text = {}, .a = static_cast<double>(1 + m_r.below(3))});
    return a;
}

Generated Generator::run(int actionCount, std::uint64_t seed) {
    m_budget = 20 + static_cast<int>(m_r.below(50));
    m_program.seed = seed;
    m_program.theme = theme();
    m_program.root = root();
    std::vector<Action> actions;
    actions.reserve(static_cast<std::size_t>(std::max(0, actionCount)));
    for (int i = 0; i < actionCount; ++i)
        actions.push_back(action());
    return Generated{.program = std::move(m_program), .actions = std::move(actions)};
}

/// `text` in a Lua long bracket that it can't close.
std::string longString(std::string_view text) {
    std::string eq;
    while (text.find("]" + eq + "]") != std::string_view::npos)
        eq += "=";
    return "[" + eq + "[\n" + std::string{text} + "]" + eq + "]";
}

/// A string literal for typed text (no quotes or backslashes in it).
std::string textLiteral(std::string_view text) { return quote(text); }

std::string setupWith(const Program& p, const std::vector<StateKey>& state) {
    std::string out = "-- churn seed " + std::to_string(p.seed) + "\n";
    out += helpers;
    out += "function churn.init() return {";
    bool first = true;
    for (const StateKey& k : state) {
        out += (first ? " " : ", ") + k.name + " = " + k.initial;
        first = false;
    }
    out += first ? "} end\n" : " } end\n";
    out += "function churn.theme() return " + p.theme + " end\n";
    out += "s = state(churn.init())\ntheme(churn.theme())\n";
    out += "root = " + (p.root ? p.root->lua() : std::string{"ApplicationWindow {}"}) + "\n";
    return out;
}

} // namespace

std::string Program::setup() const { return setupWith(*this, state); }

Generated generate(const Model& model, Random& random, int actionCount, std::uint64_t seed) {
    return Generator{model, random}.run(actionCount, seed);
}

std::string failingScript(std::string_view script, int where) {
    if (where == 1) return "error('churn: a reload that fails at its start')\n" + std::string{script};
    return std::string{script} + "\nerror('churn: a reload that fails at its end')\n";
}

std::string describe(const Op& op) {
    switch (op.kind) {
    case Op::Kind::Lua: return "lua " + op.text;
    case Op::Kind::Frames: return std::format("frames {}", op.a);
    case Op::Kind::Advance: return std::format("advance {}s", op.a);
    case Op::Kind::Size: return std::format("size {} x {}", op.a, op.b);
    case Op::Kind::Text: return "text " + op.text;
    case Op::Kind::Reload: return "reload";
    case Op::Kind::ReloadFail: return std::format("reload failing at the {}", op.a == 0.0 ? "end" : "start");
    case Op::Kind::Sample: return "sample";
    }
    return "?";
}

std::string execute(HeadlessFrame& h, const Op& op, const std::string& script, const std::function<void()>& frame,
                    const std::function<std::string()>& sample) {
    std::string error;
    switch (op.kind) {
    case Op::Kind::Lua:
        if (std::string e = h.run(op.text); !e.empty()) error = "error in `" + op.text + "`: " + e;
        break;
    case Op::Kind::Frames:
        for (int i = 0; i < static_cast<int>(op.a); ++i)
            frame();
        break;
    case Op::Kind::Advance: h.advanceTime(op.a); break;
    case Op::Kind::Size: h.setSize(static_cast<float>(op.a), static_cast<float>(op.b)); break;
    case Op::Kind::Text: ImGui::GetIO().AddInputCharactersUTF8(op.text.c_str()); break;
    case Op::Kind::Reload:
        if (std::string e = h.reload(script); !e.empty()) error = "the reload failed: " + e;
        break;
    case Op::Kind::ReloadFail:
        if (h.reload(failingScript(script, static_cast<int>(op.a))).empty()) error = "the failing reload succeeded";
        break;
    case Op::Kind::Sample:
        if (sample) {
            error = sample();
        } else {
            if (std::string e = h.run("churn.reset()"); !e.empty()) error = "churn.reset(): " + e;
            for (int i = 0; i < 3; ++i)
                frame();
        }
        break;
    }
    if (error.empty())
        for (const std::string& e : luaui::errors())
            error += (error.empty() ? "" : "\n") + e;
    luaui::clearErrors();
    return error;
}

std::string reproText(const Program& program, const std::vector<Action>& cycle, std::string_view comment) {
    // The state keys something refers to.
    std::string body = program.root ? program.root->lua() : std::string{};
    for (const Action& a : cycle)
        for (const Op& op : a.ops)
            body += "\n" + op.text;
    const auto used = [&](const std::string& name) {
        for (std::size_t at = body.find(name); at != std::string::npos; at = body.find(name, at + 1)) {
            const std::size_t end = at + name.size();
            const bool startOk = at > 0 && (body[at - 1] == '.' || body[at - 1] == '"');
            const bool endOk =
                end >= body.size() || !(std::isalnum(static_cast<unsigned char>(body[end])) != 0 || body[end] == '_');
            if (startOk && endOk) return true;
        }
        // The windows' dock keys are read as s["wd" .. (n % 3)].
        return name.starts_with("wd") && body.find("\"wd\" ..") != std::string::npos;
    };
    std::vector<StateKey> state;
    for (const StateKey& k : program.state)
        if (used(k.name)) state.push_back(k);
    std::string out;
    std::string_view rest = comment;
    while (!rest.empty()) {
        const auto nl = rest.find('\n');
        out += "-- " + std::string{rest.substr(0, nl)} + "\n";
        rest = nl == std::string_view::npos ? std::string_view{} : rest.substr(nl + 1);
    }
    out += "return {\n    setup = " + longString(setupWith(program, state)) + ",\n    cycle = {\n";
    for (const Action& a : cycle) {
        out += "        {";
        bool first = true;
        for (const Op& op : a.ops) {
            out += first ? " " : ", ";
            first = false;
            switch (op.kind) {
            case Op::Kind::Lua: {
                std::string eq;
                while (op.text.find("]" + eq + "]") != std::string::npos)
                    eq += "=";
                out += "{ lua = [" + eq + "[" + op.text + "]" + eq + "] }";
                break;
            }
            case Op::Kind::Frames: out += std::format("{{ frames = {} }}", op.a); break;
            case Op::Kind::Advance: out += std::format("{{ advance = {} }}", op.a); break;
            case Op::Kind::Size: out += std::format("{{ size = {{ {}, {} }} }}", op.a, op.b); break;
            case Op::Kind::Text: out += "{ text = " + textLiteral(op.text) + " }"; break;
            case Op::Kind::Reload: out += "{ reload = true }"; break;
            case Op::Kind::ReloadFail: out += std::format("{{ reload = false, at = {} }}", op.a); break;
            case Op::Kind::Sample: out += "{ sample = true }"; break;
            }
        }
        out += " },\n";
    }
    out += "    },\n}\n";
    return out;
}

std::optional<Repro> parseRepro(std::string_view text, std::string& error) {
    lua::State* state = lua::newstate();
    lua::openbase(state);
    Repro repro;
    const auto fail = [&](std::string why) {
        error = std::move(why);
        lua::close(state);
        return std::nullopt;
    };
    if (lua::loadbuffer(state, text, "=repro") != lua::ok || lua::pcall(state, 0, 1, 0) != lua::ok)
        return fail(lua::toStringAny(state, -1));
    if (!lua::istable(state, -1)) return fail("a repro returns a table");
    if (lua::getfield(state, -1, "setup") != lua::Type::String) return fail("setup: a string expected");
    repro.setup = std::string{lua::tostring(state, -1)};
    lua::pop(state);
    if (lua::getfield(state, -1, "cycle") != lua::Type::Table) return fail("cycle: a table expected");
    const auto number = [&](int idx, const char* key, double& out) {
        const bool found = lua::getfield(state, idx, key) == lua::Type::Number;
        if (found) out = lua::tonumber(state, -1);
        lua::pop(state);
        return found;
    };
    const int cycle = lua::gettop(state);
    for (lua::Integer i = 1;; ++i) {
        if (lua::rawgeti(state, cycle, i) != lua::Type::Table) break;
        const int actionAt = lua::gettop(state);
        Action action;
        for (lua::Integer j = 1;; ++j) {
            lua::settop(state, actionAt);
            if (lua::rawgeti(state, actionAt, j) != lua::Type::Table) break;
            Op op;
            const int at = lua::gettop(state);
            if (lua::getfield(state, at, "lua") == lua::Type::String) {
                op.kind = Op::Kind::Lua;
                op.text = std::string{lua::tostring(state, -1)};
            } else if (lua::getfield(state, at, "text") == lua::Type::String) {
                op.kind = Op::Kind::Text;
                op.text = std::string{lua::tostring(state, -1)};
            } else if (lua::getfield(state, at, "sample") == lua::Type::Boolean) {
                op.kind = Op::Kind::Sample;
            } else if (lua::getfield(state, at, "reload") == lua::Type::Boolean) {
                op.kind = lua::toboolean(state, -1) ? Op::Kind::Reload : Op::Kind::ReloadFail;
                number(at, "at", op.a);
            } else if (number(at, "frames", op.a)) {
                op.kind = Op::Kind::Frames;
            } else if (number(at, "advance", op.a)) {
                op.kind = Op::Kind::Advance;
            } else if (lua::getfield(state, at, "size") == lua::Type::Table) {
                op.kind = Op::Kind::Size;
                const int size = lua::gettop(state);
                lua::rawgeti(state, size, 1);
                op.a = lua::tonumber(state, -1);
                lua::rawgeti(state, size, 2);
                op.b = lua::tonumber(state, -1);
            } else {
                return fail(std::format("cycle[{}][{}]: an unknown op", i, j));
            }
            action.ops.push_back(std::move(op));
        }
        lua::settop(state, cycle);
        repro.cycle.push_back(std::move(action));
    }
    lua::close(state);
    return repro;
}

} // namespace imlui::test::churn
