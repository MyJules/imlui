// What the DatePicker and the Calendar share: the date and which dates can be picked, a base of the element, and the
// options of a calendar that shows them.
export module imlui.features.calendar.date_props;

import std;

import imlui.calendar;
import imlui.controls;
import imlui.lua.wall_clock;
import imlui.types.calendar_convert;
import imlui.types.lua_function;
import imlui.types.type_builder;

export namespace imlui {

class DateProps {
public:
    [[nodiscard]] const DateValue& date() const;
    void setDate(DateValue date);
    [[nodiscard]] const DateValue& min() const;
    void setMin(DateValue min);
    [[nodiscard]] const DateValue& max() const;
    void setMax(DateValue max);
    /// Whether a day can be picked, called with its date; unset: each one can.
    [[nodiscard]] const std::optional<LuaFunction>& dateEnabled() const;
    void setDateEnabled(std::optional<LuaFunction> fn);

protected:
    /// Whether `date` can be picked.
    [[nodiscard]] bool dateAllowed(const calendar::Date& date) const;
    /// A calendar with these props at `now`. The options point to `locale`, and to this.
    [[nodiscard]] CalendarOptions calendarOptions(const luaui::WallClock& now, const calendar::Locale& locale) const;

    DateValue m_date;

private:
    [[nodiscard]] bool enabledByScript(const calendar::Date& date) const;

    DateValue m_min, m_max;
    std::optional<LuaFunction> m_enabled;
};

/// Declares `date`, `min`, `max` and `dateEnabled`, held by DateProps.
template <class T>
    requires std::derived_from<T, DateProps>
TypeBuilder<T>& dateProps(TypeBuilder<T>& type) {
    return type.property("date", &DateProps::date, &DateProps::setDate)
        .doc("**Two-way.** The date, `\"YYYY-MM-DD\"` (years 0001 to 9999); `\"\"` is none. Shown as it is when it is "
             "outside `min` and `max`.")
        .property("min", &DateProps::min, &DateProps::setMin)
        .doc("The first date that can be picked; `\"\"` for no limit. With a `min` after the `max` none can.")
        .property("max", &DateProps::max, &DateProps::setMax)
        .doc("The last date that can be picked; `\"\"` for no limit.")
        .property("dateEnabled", &DateProps::dateEnabled, &DateProps::setDateEnabled)
        .doc("`function(date) return true end`: whether a day between `min` and `max` can be picked. Called for each "
             "day "
             "a calendar shows, on each frame it is open, so keep it quick.");
}

} // namespace imlui

module :private;

namespace imlui {

const DateValue& DateProps::date() const { return m_date; }
void DateProps::setDate(DateValue date) { m_date = date; }
const DateValue& DateProps::min() const { return m_min; }
void DateProps::setMin(DateValue min) { m_min = min; }
const DateValue& DateProps::max() const { return m_max; }
void DateProps::setMax(DateValue max) { m_max = max; }
const std::optional<LuaFunction>& DateProps::dateEnabled() const { return m_enabled; }
void DateProps::setDateEnabled(std::optional<LuaFunction> fn) { m_enabled = std::move(fn); }

// A function that raises (it is reported) disables nothing.
bool DateProps::enabledByScript(const calendar::Date& date) const {
    return !m_enabled || m_enabled->call<bool>(DateValue{date}).value_or(true);
}

bool DateProps::dateAllowed(const calendar::Date& date) const {
    return calendar::DateLimits{m_min.date, m_max.date}.contains(date) && enabledByScript(date);
}

CalendarOptions DateProps::calendarOptions(const luaui::WallClock& now, const calendar::Locale& locale) const {
    CalendarOptions o;
    o.selected = m_date.date;
    o.today = now.date;
    o.limits = {m_min.date, m_max.date};
    if (m_enabled) o.enabled = [this](const calendar::Date& d) { return enabledByScript(d); };
    o.locale = &locale;
    return o;
}

} // namespace imlui
