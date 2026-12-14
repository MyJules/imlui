// Snackbar: the snackbar (Material 3's snackbar, Fluent 2's Toast), as a typed element. Normally there is one, driven
// by ui.snackbar() and rendered by the engine as an overlay above everything (ui.__overlays).
export module imlui.ui.elements.snackbar;

import std;

import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.runtime.animation;
import imlui.runtime.clock;

export namespace imlui {

/// The snackbar: the app-wide overlay behind ui.snackbar(). Non-visual.
///
/// Props:   text = "", body = "", intent = "info", actionText = "", shownAt = -1 (clockTime() in s, ui.time(); < 0
///          hidden), duration = 4000 (ms), closable = false
/// Signals: onAction(self)
/// Two-way: shownAt
///
/// While it shows, rectOf finds the bar, and its buttons as the parts "action" and "close" (rectOf(snackbar,
/// "action")): UI tests click them.
///
/// It slides in at `shownAt`, fades out after `duration` and then writes shownAt = -1. The action or the close
/// icon start the fade-out (they move `shownAt` back). A duration that isn't a finite number >= 0 is reported, and the
/// default (4000) is used.
class Snackbar final : public Element {
public:
    static void declare(TypeBuilder<Snackbar>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] const std::string& body() const;
    void setBody(std::string body);
    [[nodiscard]] ToastIntent intent() const;
    void setIntent(ToastIntent intent);
    [[nodiscard]] const std::string& actionText() const;
    void setActionText(std::string actionText);
    [[nodiscard]] double shownAt() const; ///< s
    void setShownAt(double shownAt);
    [[nodiscard]] double duration() const; ///< ms
    void setDuration(double duration);
    [[nodiscard]] bool closable() const;
    void setClosable(bool closable);

private:
    std::string m_text;
    std::string m_body;
    ToastIntent m_intent = ToastIntent::Info;
    std::string m_actionText;
    double m_shownAt = -1.0;
    double m_duration = 4000.0; ///< as set; render() uses the default for an invalid one
    bool m_closable = false;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr double defaultDuration = 4000.0; // ms

/// NaN or infinity would never end the visible time (the bar would never hide), a negative one would end it early.
[[nodiscard]] bool validDuration(double ms) { return std::isfinite(ms) && ms >= 0.0; }

} // namespace

void Snackbar::declare(TypeBuilder<Snackbar>& type) {
    type.doc("The snackbar, a short message over the app (Fluent calls it a toast): one app-wide instance, made by "
             "the prelude and drawn by the engine above everything. Show it with `ui.snackbar(text, opts)`; you don't "
             "normally create one. Non-visual.\n"
             "The bar is as wide as its content, 344-672dp (at most the viewport less 16dp on each side); a long "
             "message wraps.")
        .property("text", &Snackbar::text, &Snackbar::setText)
        .doc("The message (Fluent: the toast's title, Semibold).")
        .property("body", &Snackbar::body, &Snackbar::setBody)
        .doc("More text below the message, `\"\"` for none (Fluent: the toast's body, Regular; Material: further "
             "lines of the message).")
        .property("intent", &Snackbar::intent, &Snackbar::setIntent)
        .doc("`\"info\"` (default), `\"success\"`, `\"warning\"` or `\"error\"`: under design \"fluent\" the "
             "toast's icon and its color; Material's snackbar has no intents and ignores it.")
        .property("actionText", &Snackbar::actionText, &Snackbar::setActionText)
        .doc("The action button's label; `\"\"` for none.")
        .property("shownAt", &Snackbar::shownAt, &Snackbar::setShownAt)
        .animatable(false)
        .doc("Two-way. When it was shown (`ui.time()`, seconds); < 0 hides it (-1 by default). Written back as -1 "
             "once it has faded out; the action and the close icon move it back to start the fade.")
        .property("duration", &Snackbar::duration, &Snackbar::setDuration)
        .animatable(false)
        .doc("The visible time in ms (4000), after a 0.18s slide-in and before a 0.15s fade. Another value than a "
             "finite number >= 0 is reported, and 4000 is used.")
        .property("closable", &Snackbar::closable, &Snackbar::setClosable)
        .doc("Shows a close icon (`false`).")
        .signal<>("onAction")
        .doc("Called when the action is clicked (the snackbar then fades out; a handler that shows it again, "
             "`ui.snackbar()`, keeps it shown).")
        .nonVisual();
}

void Snackbar::render(Frame& frame) {
    if (m_shownAt < 0) return;
    const double now = clockTime();
    const double dur = (validDuration(m_duration) ? m_duration : defaultDuration) / 1000.0;
    const double age = now - m_shownAt;
    // The skin's timing (Material's 0.18 s in and 0.15 s out by default).
    const Skin::SnackbarTiming timing = skin().snackbarTiming();
    const bool still = motion::reduced();
    const double slideInSeconds = std::max(still ? 0.0 : timing.enterSeconds, 1e-3);
    const double fadeOutSeconds = std::max(still ? 0.0 : timing.exitSeconds, 1e-3);
    float t = static_cast<float>(std::min(1.0, age / slideInSeconds));
    if (still) t = 1.0f;
    if (age > dur) t = static_cast<float>(std::max(0.0, 1.0 - (age - dur) / fadeOutSeconds));
    if (age > dur + fadeOutSeconds) {
        m_shownAt = -1.0;
        notify("shownAt");
        return;
    }
    // Animate the slide-in and the fade-out; in between, wake up when the fade starts.
    if (age < slideInSeconds || age > dur)
        frame.requestFrame();
    else
        frame.requestFrameAfter(dur - age);
    const SnackbarResult r = skin().snackbar(
        {.message = m_text, .body = m_body, .action = m_actionText, .intent = m_intent, .closeIcon = m_closable}, t);
    // Where it showed, for rectOf: the bar, and its buttons as the parts "action" and "close".
    const auto shown = [&](const DrawnRect& rect, std::string_view part) {
        if (!rect.empty()) frame.recordRect({rect.x, rect.y}, {rect.width, rect.height}, part);
    };
    shown(r.bar, {});
    shown(r.action, "action");
    shown(r.close, "close");
    const bool acted = r.acted;
    if (r.closed || acted) {
        // fade out now
        m_shownAt = now - dur;
        notify("shownAt");
    }
    // After the fade's write: a handler that shows the bar again (ui.snackbar sets shownAt) has the last word.
    if (acted) emit("onAction");
}

const std::string& Snackbar::text() const { return m_text; }
void Snackbar::setText(std::string text) { m_text = std::move(text); }
const std::string& Snackbar::body() const { return m_body; }
void Snackbar::setBody(std::string body) { m_body = std::move(body); }
ToastIntent Snackbar::intent() const { return m_intent; }
void Snackbar::setIntent(ToastIntent intent) { m_intent = intent; }
const std::string& Snackbar::actionText() const { return m_actionText; }
void Snackbar::setActionText(std::string actionText) { m_actionText = std::move(actionText); }
double Snackbar::shownAt() const { return m_shownAt; }
void Snackbar::setShownAt(double shownAt) { m_shownAt = shownAt; }
double Snackbar::duration() const { return m_duration; }
void Snackbar::setDuration(double duration) {
    // The sync calls the setter only on a changed value, but NaN never equals itself: report it once.
    const bool same = duration == m_duration || (std::isnan(duration) && std::isnan(m_duration));
    m_duration = duration;
    if (!same && !validDuration(duration))
        luaui::reportError(
            std::format("Snackbar.duration: {} ms is not a finite number >= 0, {} is used", duration, defaultDuration));
}
bool Snackbar::closable() const { return m_closable; }
void Snackbar::setClosable(bool closable) { m_closable = closable; }

} // namespace imlui
