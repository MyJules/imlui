// TimePicker: a text field for a time of day that opens a list of times or boxes to enter it, as a typed element.
export module imlui.features.calendar.time_picker;

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.lua.wall_clock;
import imlui.features.calendar.neutral;
import imlui.types.calendar_convert;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.features.calendar.picker_field;

export namespace imlui {

/// A field that shows a time of day, typed in or picked in the popup it opens.
///
/// Props:   time = "", min = "", max = "", seconds = false, minuteStep = unset, label = "", placeholderText = unset,
///          supportingText = "", variant = "filled" ("outlined"), error = false, required = false,
///          labelPosition = "top" ("side"), clearable = false, editable = true, locale = unset
/// Raw:     width
/// Signals: onTimeChanged(self, time), onRejected(self, text)
/// Two-way: time
class TimePicker final : public PickerField {
public:
    static void declare(TypeBuilder<TimePicker>& type);

    [[nodiscard]] const TimeValue& time() const;
    void setTime(TimeValue time);
    [[nodiscard]] const TimeValue& min() const;
    void setMin(TimeValue min);
    [[nodiscard]] const TimeValue& max() const;
    void setMax(TimeValue max);
    [[nodiscard]] bool seconds() const;
    void setSeconds(bool seconds);
    /// Unset: the design's.
    [[nodiscard]] std::optional<int> minuteStep() const;
    void setMinuteStep(std::optional<int> step);

protected:
    [[nodiscard]] std::string valueText() override;
    [[nodiscard]] std::string typeHint() override;
    [[nodiscard]] std::string_view icon() const override;
    bool takeText(std::string_view text) override;
    void clearValue() override;
    Popup renderPopup(Frame& frame, ImVec2 a, ImVec2 b) override;

private:
    [[nodiscard]] calendar::TimeLimits limits() const;
    void take(std::optional<calendar::Time> time);

    TimeValue m_time, m_min, m_max;
    bool m_seconds = false;
    std::optional<int> m_minuteStep;
    TimePopupState m_popup;
};

} // namespace imlui

module :private;

namespace imlui {

void TimePicker::declare(TypeBuilder<TimePicker>& type) {
    type.doc("A text field for a `time` of day (two-way). It opens Material's time input (a box for the hour and one "
             "for the minute, AM and PM, taken by OK) or Fluent's list of times. The time can be typed too: `14:30`, "
             "`2:30 pm`, `930`.\n"
             "Natural size: 280dp wide (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus a line for the supporting text.")
        .property("time", &TimePicker::time, &TimePicker::setTime)
        .doc("**Two-way.** The time, `\"HH:MM\"` or `\"HH:MM:SS\"` on the 24-hour clock (whatever the locale shows); "
             "`\"\"` is none. Written back with the seconds when `seconds` is set.")
        .property("min", &TimePicker::min, &TimePicker::setMin)
        .doc("The first time that can be picked, and where Fluent's list starts; `\"\"` for no limit. With a `min` "
             "after "
             "the `max` none can (a range over midnight isn't one). Without `seconds`, one that has them starts at the "
             "next whole minute.")
        .property("max", &TimePicker::max, &TimePicker::setMax)
        .doc("The last time that can be picked; `\"\"` for no limit.")
        .property("seconds", &TimePicker::seconds, &TimePicker::setSeconds)
        .doc("Shows and takes seconds too.")
        .property("minuteStep", &TimePicker::minuteStep, &TimePicker::setMinuteStep)
        .doc("The minutes between the times Fluent's list offers (unset: 30), and what Up and Down add in Material's "
             "minute box (unset: 1). Any other minute can still be typed.");
    type.extends<PickerField>();
    type.signal<TimeValue>("onTimeChanged", {"time"})
        .doc(
            "Called when the user picked, typed or cleared the time, with the new `time` (after it was written back).");
}

calendar::TimeLimits TimePicker::limits() const {
    calendar::TimeLimits limits{m_min.time, m_max.time};
    // Without seconds only whole minutes are written: from the first one that isn't before `min`.
    if (!m_seconds && limits.min && limits.min->second > 0) {
        const int minute = limits.min->hour * 60 + limits.min->minute + 1;
        if (minute == 24 * 60) return {calendar::Time{23, 59, 0}, calendar::Time{0, 0, 0}}; // none is left
        limits.min = calendar::Time{minute / 60, minute % 60, 0};
    }
    return limits;
}

std::string TimePicker::valueText() {
    return m_time.time ? calendar::formatTime(*m_time.time, resolvedLocale(), m_seconds) : std::string{};
}
std::string TimePicker::typeHint() {
    const calendar::Locale& locale = resolvedLocale();
    std::string hint = "HH" + locale.timeSeparator + "MM";
    if (m_seconds) hint += locale.timeSeparator + "SS";
    return locale.hour24 ? hint : hint + " " + locale.am;
}
std::string_view TimePicker::icon() const { return calendar::calendarLook().pickerChrome().timeIcon; }

void TimePicker::take(std::optional<calendar::Time> time) {
    if (m_time.time == time) return;
    m_time = {time, m_seconds};
    notify("time"); // writes it back and emits onTimeChanged(time)
}
void TimePicker::clearValue() { take(std::nullopt); }

bool TimePicker::takeText(std::string_view text) {
    std::optional<calendar::Time> time = calendar::parseTime(text, resolvedLocale());
    if (!time) return false;
    if (!m_seconds) {
        time->second = 0;
        // The time it has already, whose seconds don't show, is no change.
        if (m_time.time && m_time.time->hour == time->hour && m_time.time->minute == time->minute) return true;
    }
    if (time != m_time.time && !limits().contains(*time)) return false;
    take(time);
    return true;
}

PickerField::Popup TimePicker::renderPopup(Frame&, ImVec2 a, ImVec2 b) {
    if (!ImGui::IsPopupOpen(popupId)) {
        m_popup = {};
        return {};
    }
    const calendar::Time now = luaui::wallClock(luaState()).time;
    TimePopupOptions o;
    o.selected = m_time.time;
    o.limits = limits();
    o.selectedAllowed = m_time.time && calendar::TimeLimits{m_min.time, m_max.time}.contains(*m_time.time);
    o.initial = o.limits.clamp({now.hour, now.minute, 0});
    o.minuteStep = m_minuteStep.value_or(0);
    o.seconds = m_seconds;
    o.locale = &resolvedLocale();
    o.large = large();
    o.clearable = clearable();
    TimePopupResult res = calendar::calendarLook().timePopup(popupId, a, b, m_popup, o);
    if (res.cleared)
        clearValue();
    else if (res.picked)
        take(res.picked);
    const bool chosen = res.cleared || res.picked;
    return {.open = res.open && !chosen, .chosen = chosen, .parts = std::move(res.parts)};
}

const TimeValue& TimePicker::time() const { return m_time; }
void TimePicker::setTime(TimeValue time) { m_time = time; }
const TimeValue& TimePicker::min() const { return m_min; }
void TimePicker::setMin(TimeValue min) { m_min = min; }
const TimeValue& TimePicker::max() const { return m_max; }
void TimePicker::setMax(TimeValue max) { m_max = max; }
bool TimePicker::seconds() const { return m_seconds; }
void TimePicker::setSeconds(bool seconds) { m_seconds = seconds; }
std::optional<int> TimePicker::minuteStep() const { return m_minuteStep; }
void TimePicker::setMinuteStep(std::optional<int> step) {
    // At least a minute, at most a day.
    m_minuteStep = step ? std::optional{std::clamp(*step, 1, 24 * 60)} : std::nullopt;
}

} // namespace imlui
