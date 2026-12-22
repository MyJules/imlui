// The `locale` of the DatePicker, the Calendar and the TimePicker: a base of the element, like StackAlign, holding what
// its property syncs and the locale it makes with the app's.
export module imlui.features.calendar.picker_locale;

import std;

import imlui.calendar;
import imlui.calendar.locale;
import imlui.lua.errors;
import imlui.types.calendar_convert;
import imlui.types.type_builder;

export namespace imlui {

class PickerLocale {
public:
    /// Unset: the app's.
    [[nodiscard]] const std::optional<calendar::LocaleOptions>& locale() const;
    void setLocale(std::optional<calendar::LocaleOptions> options);

protected:
    /// The app's locale with this element's settings, as of now: the element's own, which changes only on the next
    /// call (the app's may change while a frame draws with it, by a script it calls).
    [[nodiscard]] const calendar::Locale& resolvedLocale();

private:
    std::optional<calendar::LocaleOptions> m_options;
    calendar::Locale m_resolved;
    std::optional<std::uint64_t> m_generation; ///< the appLocaleGeneration() m_resolved is of; unset: none yet
};

/// Declares `locale`, held by PickerLocale.
template <class T>
    requires std::derived_from<T, PickerLocale>
TypeBuilder<T>& localeProp(TypeBuilder<T>& type) {
    return type.property("locale", &PickerLocale::locale, &PickerLocale::setLocale)
        .doc("How this one writes dates and times (a DateLocale: `{ firstDayOfWeek = \"monday\", dateFormat = "
             "\"dd.MM.yyyy\", hour24 = true }`...), over the app's, `dateLocale { ... }`. Unset: the app's.");
}

} // namespace imlui

module :private;

namespace imlui {

const std::optional<calendar::LocaleOptions>& PickerLocale::locale() const { return m_options; }
void PickerLocale::setLocale(std::optional<calendar::LocaleOptions> options) {
    if (options)
        for (const std::string& problem : calendar::problemsOf(*options))
            luaui::reportError("locale." + problem);
    m_options = std::move(options);
    m_generation.reset();
}

// The element's own copy, made again only when the app's locale or the element's options changed: a frame draws with it
// by reference, and a dateEnabled that changes the app's locale meanwhile leaves it as it is until the next call.
const calendar::Locale& PickerLocale::resolvedLocale() {
    if (m_generation != calendar::appLocaleGeneration()) {
        m_generation = calendar::appLocaleGeneration();
        m_resolved = m_options ? calendar::applied(calendar::appLocale(), *m_options) : calendar::appLocale();
    }
    return m_resolved;
}

} // namespace imlui
