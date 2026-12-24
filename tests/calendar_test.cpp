// The calendar's logic (imlui.calendar, imlui.calendar.locale): parsing and writing dates and times, leap years, the
// ends of the calendar, a month's grid, limits, the locale's parts, and the OS's first day of the week by country.
#include <gtest/gtest.h>

import std;

import imlui.calendar;
import imlui.calendar.locale;
import imlui.platform.date_preferences;

using namespace imlui;
using namespace imlui::calendar;

namespace {

Date date(int y, unsigned m, unsigned d) { return {std::chrono::year{y}, std::chrono::month{m}, std::chrono::day{d}}; }
std::string iso(const std::optional<Date>& d) { return d ? isoDate(*d) : "none"; }
std::string iso(const std::optional<Time>& t) { return t ? isoTime(*t, true) : "none"; }

constexpr std::string_view today = "2026-12-07";
std::string parsed(std::string_view text, const Locale& l = {}) {
    return iso(parseDate(text, l, *parseIsoDate(today)));
}
std::string parsedTime(std::string_view text, const Locale& l = {}) { return iso(parseTime(text, l)); }

Locale withFormat(std::string format) {
    Locale l;
    l.dateFormat = std::move(format);
    return l;
}

} // namespace

TEST(CalendarTest, IsoDates) {
    for (const std::string_view ok : {"2026-12-07", "0001-01-01", "9999-12-31", "2024-02-29", "2000-02-29"})
        EXPECT_EQ(iso(parseIsoDate(ok)), ok);
    EXPECT_EQ(isoDate(date(987, 6, 5)), "0987-06-05");
    for (const std::string_view bad :
         {"", "2026-12-7", "2026-13-01", "2026-00-10", "2026-02-30", "2023-02-29", "1900-02-29", "0000-01-01",
          "2026/12/07", " 2026-12-07", "2026-12-07 ", "2026-12-07T00:00", "+026-12-07", "-026-12-07", "2026-1a-07"})
        EXPECT_FALSE(parseIsoDate(bad)) << bad;
}

TEST(CalendarTest, IsoTimes) {
    EXPECT_EQ(iso(parseIsoTime("00:00")), "00:00:00");
    EXPECT_EQ(iso(parseIsoTime("23:59:59")), "23:59:59");
    EXPECT_EQ(isoTime({9, 5, 7}, false), "09:05");
    EXPECT_EQ(isoTime({9, 5, 7}, true), "09:05:07");
    EXPECT_EQ(isoTime({23, 59, 59}, true), "23:59:59");
    for (const std::string_view bad : {"", "24:00", "12:60", "12:00:60", "9:00", "12", "12:00 ", "12-00", "1a:00"})
        EXPECT_FALSE(parseIsoTime(bad)) << bad;
}

TEST(CalendarTest, MovingStopsAtTheEnds) {
    EXPECT_EQ(iso(addDays(date(2024, 2, 28), 1)), "2024-02-29");
    EXPECT_EQ(iso(addDays(date(2023, 2, 28), 1)), "2023-03-01");
    EXPECT_EQ(iso(addMonths(date(2024, 1, 31), 1)), "2024-02-29");
    EXPECT_EQ(iso(addMonths(date(2023, 1, 31), 1)), "2023-02-28");
    EXPECT_EQ(iso(addMonths(date(2024, 2, 29), 12)), "2025-02-28");
    EXPECT_EQ(iso(addMonths(date(2026, 1, 15), -1)), "2025-12-15");
    EXPECT_EQ(iso(addDays(minDate, -1)), "0001-01-01");
    EXPECT_EQ(iso(addDays(maxDate, 400)), "9999-12-31");
    EXPECT_TRUE(supported(addMonths(minDate, -1)));
    EXPECT_TRUE(supported(addMonths(maxDate, 12)));
    EXPECT_EQ(addMonths(monthOf(maxDate), 1), monthOf(maxDate));
    EXPECT_EQ(addMonths(monthOf(minDate), -12), monthOf(minDate));
}

TEST(CalendarTest, AMonthsGrid) {
    const Month december = monthOf(date(2026, 12, 7)); // the 1st is a Tuesday
    EXPECT_EQ(iso(gridDay(december, 0, 0, 0)), "2026-11-29");
    EXPECT_EQ(iso(gridDay(december, 0, 0, 2)), "2026-12-01");
    EXPECT_EQ(iso(gridDay(december, 1, 0, 0)), "2026-11-30");
    EXPECT_EQ(iso(gridDay(december, 6, 0, 3)), "2026-12-01");
    EXPECT_EQ(iso(gridDay(december, 0, 5, 6)), "2027-01-09");
    // Every month holds its 1st in the first row and its last day in the grid, in every week.
    for (int first = 0; first < weekDays; ++first) {
        for (Month m = monthOf(date(2023, 1, 1)); m < monthOf(date(2029, 1, 1)); m = addMonths(m, 1)) {
            int days = 0;
            for (int i = 0; i < weekRows * weekDays; ++i) {
                const auto d = gridDay(m, first, i / weekDays, i % weekDays);
                ASSERT_TRUE(d);
                EXPECT_EQ(weekdayOf(*d), (first + i) % weekDays);
                if (monthOf(*d) == m) ++days;
                if (*d == firstDay(m)) {
                    EXPECT_LT(i, weekDays);
                }
            }
            EXPECT_EQ(days, static_cast<int>(static_cast<unsigned>(lastDay(m).day())));
        }
    }
    // Beyond the calendar's ends there is no day. (January 1st of the year 1 is a Monday.)
    EXPECT_FALSE(gridDay(monthOf(minDate), 0, 0, 0));
    EXPECT_EQ(iso(gridDay(monthOf(minDate), 0, 0, 1)), "0001-01-01");
    EXPECT_FALSE(gridDay(monthOf(maxDate), 0, 5, 6));
    // What a cell shows: the day's number, padded to two characters for the terminal's columns.
    for (unsigned d = 1; d <= 31; ++d) {
        EXPECT_EQ(dayLabel(date(2026, 12, d)), std::format("{}", d));
        EXPECT_EQ(dayLabel(date(2026, 12, d), true), std::format("{:2}", d));
    }
}

TEST(CalendarTest, Limits) {
    const DateLimits year{date(2026, 1, 1), date(2026, 12, 31)};
    EXPECT_TRUE(year.contains(date(2026, 1, 1)));
    EXPECT_TRUE(year.contains(date(2026, 12, 31)));
    EXPECT_FALSE(year.contains(date(2027, 1, 1)));
    EXPECT_EQ(year.clamp(date(2030, 1, 1)), date(2026, 12, 31));
    EXPECT_TRUE(DateLimits{}.contains(minDate));
    const DateLimits none{date(2026, 12, 31), date(2026, 1, 1)};
    EXPECT_TRUE(none.empty());
    EXPECT_FALSE(none.contains(date(2026, 6, 1)));
    EXPECT_EQ(none.clamp(date(2026, 6, 1)), date(2026, 6, 1));
}

TEST(CalendarTest, WritesDatesByAPattern) {
    const Date d = date(2026, 3, 5); // a Thursday
    const Locale l;
    EXPECT_EQ(formatDate(d, "MM/dd/yyyy", l), "03/05/2026");
    EXPECT_EQ(formatDate(d, "d.M.yy", l), "5.3.26");
    EXPECT_EQ(formatDate(d, "EEEE, MMMM d", l), "Thursday, March 5");
    EXPECT_EQ(formatDate(d, "EEE d MMM yyyy", l), "Thu 5 Mar 2026");
    EXPECT_EQ(formatDate(d, "d 'de' MMMM ''yy", l), "5 de March '26");
    EXPECT_EQ(formatDate(date(7, 1, 1), "yyyy", l), "0007");
    EXPECT_EQ(formatDate(d, "", l), "");
    EXPECT_EQ(formatDate(d, "'open", l), "open");
    EXPECT_EQ(dateHint("MM/dd/yyyy"), "MM/DD/YYYY");
    EXPECT_EQ(dateHint("d.M.yyyy"), "D.M.YYYY");
}

TEST(CalendarTest, ReadsTypedDates) {
    EXPECT_EQ(parsed("12/24/2026"), "2026-12-24");
    EXPECT_EQ(parsed(" 1-5-27 "), "2027-01-05");
    EXPECT_EQ(parsed("1 5 2027"), "2027-01-05");
    EXPECT_EQ(parsed("12/24"), "2026-12-24");
    EXPECT_EQ(parsed("12242026"), "2026-12-24");
    EXPECT_EQ(parsed("2026-12-24"), "2026-12-24");
    EXPECT_EQ(parsed("December 24, 2026"), "2026-12-24");
    EXPECT_EQ(parsed("24 dec 2026"), "2026-12-24");
    EXPECT_EQ(parsed("7 dec"), "2026-12-07");
    EXPECT_EQ(parsed("1/1/46"), "2046-01-01"); // 20 years ahead
    EXPECT_EQ(parsed("1/1/47"), "1947-01-01");
    EXPECT_EQ(parsed("2/29/2024"), "2024-02-29");
    for (const std::string_view bad :
         {"", "x", "2/30/2026", "2/29/2023", "13/1/2026", "0/1/2026", "1/1/99999999999999999999", "1/1/20260",
          "1/2/3/4", "99999999999999999999", "De 24 2026", "12/24/2026 x"})
        EXPECT_EQ(parsed(bad), "none") << bad;
    const Locale german = withFormat("dd.MM.yyyy");
    EXPECT_EQ(parsed("5.1.2027", german), "2027-01-05");
    EXPECT_EQ(parsed("24.12", german), "2026-12-24");
    EXPECT_EQ(parsed("24122026", german), "2026-12-24");
    const Locale year = withFormat("yyyy/MM/dd");
    EXPECT_EQ(parsed("2027/1/5", year), "2027-01-05");
    EXPECT_EQ(parsed("1/5", year), "2026-01-05");
    // Near the calendar's ends a two-digit year is in its first or last 100 years, not beyond them.
    EXPECT_EQ(iso(parseDate("1/1/05", {}, date(9990, 6, 1))), "9905-01-01");
    EXPECT_EQ(iso(parseDate("1/1/95", {}, date(9990, 6, 1))), "9995-01-01");
    EXPECT_EQ(iso(parseDate("1/1/30", {}, date(5, 6, 1))), "0030-01-01");
}

// What a field shows is what it takes back.
TEST(CalendarTest, AWrittenDateReadsBack) {
    for (const std::string_view format : {"MM/dd/yyyy", "d.M.yyyy", "yyyy-MM-dd", "d MMMM yyyy", "MMM d, yyyy",
                                          "EEEE, d MMMM yyyy", "EEE d MMM yyyy"}) {
        const Locale l = withFormat(std::string{format});
        for (Date d = date(2023, 12, 1); d < date(2024, 4, 1); d = addDays(d, 1))
            EXPECT_EQ(parsed(formatDate(d, l.dateFormat, l), l), iso(d)) << format;
    }
    for (const bool hour24 : {false, true}) {
        Locale l;
        l.hour24 = hour24;
        for (int s = 0; s < 24 * 3600; s += 607) {
            const Time t{s / 3600, s / 60 % 60, s % 60};
            EXPECT_EQ(parsedTime(formatTime(t, l, true), l), isoTime(t, true));
        }
    }
}

// So does every day of a year in other languages, where a short weekday may be a month's name too ("mar": martes, marzo),
// names begin alike (juin, juillet) or hold spaces, hyphens and digits ("segunda-feira", "Tháng 3").
TEST(CalendarTest, AWrittenDateReadsBackInEveryLanguage) {
    using Names = std::vector<std::string>;
    struct Language {
        std::string_view name;
        Names months, monthsShort, weekdays, weekdaysShort;
    };
    const std::vector<Language> languages{
        {"Spanish",
         {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre",
          "noviembre", "diciembre"},
         {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sept", "oct", "nov", "dic"},
         {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"},
         {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"}},
        {"Italian",
         {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre",
          "novembre", "dicembre"},
         {"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic"},
         {"domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"},
         {"dom", "lun", "mar", "mer", "gio", "ven", "sab"}},
        {"French",
         {"janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août", "septembre", "octobre", "novembre",
          "décembre"},
         {"janv.", "févr.", "mars", "avr.", "mai", "juin", "juil.", "août", "sept.", "oct.", "nov.", "déc."},
         {"dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"},
         {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."}},
        {"Portuguese",
         {"janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho", "agosto", "setembro", "outubro",
          "novembro", "dezembro"},
         {"jan.", "fev.", "mar.", "abr.", "mai.", "jun.", "jul.", "ago.", "set.", "out.", "nov.", "dez."},
         {"domingo", "segunda-feira", "terça-feira", "quarta-feira", "quinta-feira", "sexta-feira", "sábado"},
         {"dom.", "seg.", "ter.", "qua.", "qui.", "sex.", "sáb."}},
        {"Vietnamese",
         {"Tháng 1", "Tháng 2", "Tháng 3", "Tháng 4", "Tháng 5", "Tháng 6", "Tháng 7", "Tháng 8", "Tháng 9", "Tháng 10",
          "Tháng 11", "Tháng 12"},
         {"Thg 1", "Thg 2", "Thg 3", "Thg 4", "Thg 5", "Thg 6", "Thg 7", "Thg 8", "Thg 9", "Thg 10", "Thg 11", "Thg 12"},
         {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"},
         {"CN", "Th 2", "Th 3", "Th 4", "Th 5", "Th 6", "Th 7"}},
    };
    for (const Language& language : languages) {
        for (const bool given : {true, false}) {
            LocaleOptions o;
            o.months = language.months;
            o.weekdays = language.weekdays;
            if (given) {
                o.monthsShort = language.monthsShort;
                o.weekdaysShort = language.weekdaysShort;
            }
            Locale l = applied({}, o);
            for (const std::string_view format :
                 {"dd/MM/yyyy", "d MMM yyyy", "d MMMM yyyy", "d MMM yy", "MMM d, yyyy", "yyyy MMM dd", "EEE dd/MM/yyyy",
                  "EEE d MMM yyyy", "d MMM yyyy EEE", "EEEE, d 'de' MMMM 'de' yyyy", "d MMM", "EEE d MMM"}) {
                l.dateFormat = format;
                int wrong = 0;
                std::string first;
                for (Date d = date(2026, 1, 1); d < date(2027, 1, 1); d = addDays(d, 1)) {
                    const std::string text = formatDate(d, l.dateFormat, l);
                    if (parsed(text, l) == iso(d)) continue;
                    if (wrong++ == 0) first = std::format("\"{}\" is read as {}", text, parsed(text, l));
                }
                EXPECT_EQ(wrong, 0) << language.name << (given ? "" : ", derived") << ", " << format << ": " << first;
            }
        }
    }
}

// A word that is a weekday's and a month's name, in what a user types.
TEST(CalendarTest, AWeekdaysNameMayBeAMonths) {
    LocaleOptions o;
    o.months = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre",
                "noviembre", "diciembre"};
    o.weekdays = {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"};
    o.dateFormat = "dd/MM/yyyy";
    Locale l = applied({}, o);
    EXPECT_EQ(parsed("6 mar 2026", l), "2026-03-06");
    EXPECT_EQ(parsed("6 MAR", l), "2026-03-06");
    EXPECT_EQ(parsed("mar 6 ene 2026", l), "2026-01-06");
    EXPECT_EQ(parsed("mar 4 mar 2026", l), "2026-03-04"); // a weekday left from before an edit
    EXPECT_EQ(parsed("mar 06/01/2026", l), "2026-01-06");
    EXPECT_EQ(parsed("mar 06012026", l), "2026-01-06");
    EXPECT_EQ(parsed("6 ene mayo 2026", l), "none");
    l.dateFormat = "EEE dd/MM/yyyy"; // a weekday first here, when that gives a date
    EXPECT_EQ(parsed("mar 7/1", l), "2026-01-07");
    EXPECT_EQ(parsed("6 mar 2026", l), "2026-03-06");
    o.weekdays = {"domingo", "segunda-feira", "terça-feira", "quarta-feira", "quinta-feira", "sexta-feira", "sábado"};
    o.dateFormat = "EEEE, d 'de' MMMM 'de' yyyy";
    EXPECT_EQ(parsed("Segunda-feira, 6 de enero de 2026", applied({}, o)), "2026-01-06");
    EXPECT_EQ(parsed("segunda 6 enero", applied({}, o)), "2026-01-06");
    EXPECT_EQ(parsed("March 2026", withFormat("MMMM yyyy")), "none"); // no day in it
}

// Short names taken from the full ones tell them apart; those that begin alike are longer.
TEST(CalendarTest, DerivedShortNamesDiffer) {
    LocaleOptions o;
    o.months = {"janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août", "septembre", "octobre",
                "novembre", "décembre"};
    const Locale l = applied({}, o);
    EXPECT_EQ(l.monthsShort, (std::array<std::string, 12>{"jan", "fév", "mar", "avr", "mai", "juin", "juil", "aoû",
                                                          "sep", "oct", "nov", "déc"}));
    EXPECT_EQ(parsed("6 juil 2026", l), "2026-07-06");
    EXPECT_EQ(parsed("6 jui 2026", l), "none"); // June or July
}

TEST(CalendarTest, Times) {
    Locale l;
    EXPECT_EQ(formatTime({0, 5, 0}, l, false), "12:05 AM");
    EXPECT_EQ(formatTime({12, 0, 0}, l, false), "12:00 PM");
    EXPECT_EQ(formatTime({15, 4, 5}, l, true), "3:04:05 PM");
    EXPECT_EQ(parsedTime("14:30"), "14:30:00");
    EXPECT_EQ(parsedTime("2:30 pm"), "14:30:00");
    EXPECT_EQ(parsedTime("2 p.m."), "14:00:00");
    EXPECT_EQ(parsedTime("12am"), "00:00:00");
    // The mark first, with or without a space before it, or between the numbers.
    EXPECT_EQ(parsedTime("PM 2:30"), "14:30:00");
    EXPECT_EQ(parsedTime(" PM 2:30"), "14:30:00");
    EXPECT_EQ(parsedTime("2 pm 30"), "14:30:00");
    EXPECT_EQ(parsedTime("2 pm noon"), "none");
    EXPECT_EQ(parsedTime("9"), "09:00:00");
    EXPECT_EQ(parsedTime("930"), "09:30:00");
    EXPECT_EQ(parsedTime("143015"), "14:30:15");
    for (const std::string_view bad : {"", "pm", "25", "12:60", "13 pm", "0 am", "1:2:3:4", "12345678", "noon"})
        EXPECT_EQ(parsedTime(bad), "none") << bad;
    l.hour24 = true;
    l.timeSeparator = ".";
    EXPECT_EQ(formatTime({9, 5, 0}, l, false), "09.05");
    EXPECT_EQ(parsedTime("9.05", l), "09:05:00");
    l.timeSeparator = " h ";
    EXPECT_EQ(parsedTime(formatTime({14, 30, 15}, l, true), l), "14:30:15");
    EXPECT_EQ(parsedTime("14H30", l), "14:30:00");

    EXPECT_EQ(timeOptions({}, 30).size(), 48u);
    EXPECT_EQ(timeOptions({}, 1).size(), 1440u);
    const std::vector<Time> some = timeOptions({Time{9, 10, 0}, Time{10, 0, 0}}, 20);
    ASSERT_EQ(some.size(), 3u);
    EXPECT_EQ(some.back(), (Time{9, 50, 0}));
    EXPECT_TRUE(timeOptions({Time{10, 0, 0}, Time{9, 0, 0}}, 30).empty());
}

// A time list's rows with their texts, a minute apart between the limits; kept while what they are made of is the same,
// made again when the locale's clock or the seconds change.
TEST(CalendarTest, ATimeListsRows) {
    Locale l;
    const TimeLimits limits{Time{8, 7, 0}, Time{17, 53, 0}};
    const TimeList& list = timeList(limits, 1, l, false);
    ASSERT_EQ(list.times, timeOptions(limits, 1));
    ASSERT_EQ(list.times.size(), 587u); // 08:07 to 17:53
    ASSERT_EQ(list.labels.size(), list.times.size());
    ASSERT_EQ(list.names.size(), list.times.size());
    EXPECT_EQ(list.names.front(), "08:07");
    EXPECT_EQ(list.labels.front(), "8:07 AM");
    EXPECT_EQ(list.names[263], "12:30");
    EXPECT_EQ(list.labels[263], "12:30 PM");
    EXPECT_EQ(list.names.back(), "17:53");
    EXPECT_EQ(list.labels.back(), "5:53 PM");
    const std::string* labels = list.labels.data();
    EXPECT_EQ(timeList(limits, 1, l, false).labels.data(), labels); // kept
    l.hour24 = true;
    EXPECT_EQ(timeList(limits, 1, l, false).labels.back(), "17:53");
    EXPECT_EQ(timeList(limits, 1, l, true).labels.back(), "17:53:00");
    EXPECT_EQ(timeList(limits, 1, l, true).names.back(), "17:53"); // a part's name has no seconds
    EXPECT_EQ(timeList({}, 0, l, false).times.size(), 1440u);       // at least a minute apart
    EXPECT_TRUE(timeList({Time{10, 0, 0}, Time{9, 0, 0}}, 30, l, false).labels.empty());
}

TEST(CalendarTest, ALocalesParts) {
    LocaleOptions o;
    o.weekdays = std::vector<std::string>{"neděle", "pondělí", "úterý", "středa", "čtvrtek", "pátek", "sobota"};
    o.firstDayOfWeek = Weekday::Monday;
    o.dateFormat = "d. M. yyyy";
    EXPECT_TRUE(problemsOf(o).empty());
    const Locale l = applied({}, o);
    EXPECT_EQ(l.weekdaysShort[4], "čtv"); // characters, not bytes
    EXPECT_EQ(l.weekdaysNarrow[2], "ú");
    EXPECT_EQ(l.firstDayOfWeek, 1);
    EXPECT_EQ(l.months[0], "January");
    EXPECT_EQ(parsed("24. 12. 2026", l), "2026-12-24");

    o.months = std::vector<std::string>{"leden"};
    EXPECT_EQ(problemsOf(o).size(), 1u);
    EXPECT_EQ(applied({}, o).months[0], "January");
}

TEST(CalendarTest, TheAppsLocaleIsOverTheOs) {
    const std::uint64_t before = appLocaleGeneration();
    injectPreferences(Preferences{Weekday::Monday, "dd.MM.yyyy", true});
    EXPECT_EQ(appLocale().firstDayOfWeek, 1);
    EXPECT_EQ(appLocale().dateFormat, "dd.MM.yyyy");
    LocaleOptions o;
    o.hour24 = false;
    EXPECT_TRUE(setAppLocale(o));
    EXPECT_FALSE(setAppLocale(o)); // no change
    EXPECT_FALSE(appLocale().hour24);
    EXPECT_EQ(appLocale().dateFormat, "dd.MM.yyyy");
    EXPECT_GT(appLocaleGeneration(), before);
    setAppLocale({});
    injectPreferences(Preferences{});
    EXPECT_EQ(appLocale(), Locale{});
    injectPreferences(std::nullopt);
}

TEST(CalendarTest, FirstWeekdayByCountry) {
    EXPECT_EQ(platform::firstWeekdayOf("US"), 0);
    EXPECT_EQ(platform::firstWeekdayOf("DE"), 1);
    EXPECT_EQ(platform::firstWeekdayOf("EG"), 6);
    EXPECT_EQ(platform::firstWeekdayOf("S "), 1);
    EXPECT_EQ(platform::firstWeekdayOf(""), 1);
}
