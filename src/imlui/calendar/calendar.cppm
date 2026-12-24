// Dates and times of day without a time zone: the arithmetic behind the DatePicker, the Calendar and the TimePicker.
//
// A date is a std::chrono::year_month_day and a time of day a Time, both plain calendar values: no instant, no zone,
// nothing to convert. Scripts hold them as ISO 8601 strings ("2026-12-07", "14:30", "14:30:15"), which compare and sort
// as the dates and times do. The supported dates are minDate..maxDate (the years 1 to 9999, what four digits write);
// every function keeps to them.
export module imlui.calendar;

import std;

export namespace imlui::calendar {

using Date = std::chrono::year_month_day;
using Month = std::chrono::year_month;

inline constexpr Date minDate{std::chrono::year{1}, std::chrono::January, std::chrono::day{1}};
inline constexpr Date maxDate{std::chrono::year{9999}, std::chrono::December, std::chrono::day{31}};

/// A time of day.
struct Time {
    int hour = 0, minute = 0, second = 0;

    [[nodiscard]] constexpr bool ok() const {
        return hour >= 0 && hour < 24 && minute >= 0 && minute < 60 && second >= 0 && second < 60;
    }
    /// Seconds since midnight.
    [[nodiscard]] constexpr int seconds() const { return hour * 3600 + minute * 60 + second; }
    friend constexpr auto operator<=>(const Time&, const Time&) = default;
};

/// A range of dates or times, each end included; an unset end doesn't limit. With `min` > `max` it is empty.
template <class T>
struct Limits {
    std::optional<T> min{}, max{};

    [[nodiscard]] constexpr bool empty() const { return min && max && *max < *min; }
    [[nodiscard]] constexpr bool contains(const T& v) const { return !(min && v < *min) && !(max && *max < v); }
    /// `v` moved to the nearest end when it is outside; `v` itself in an empty range.
    [[nodiscard]] constexpr T clamp(const T& v) const {
        if (empty()) return v;
        if (min && v < *min) return *min;
        if (max && *max < v) return *max;
        return v;
    }
    friend bool operator==(const Limits&, const Limits&) = default;
};
using DateLimits = Limits<Date>;
using TimeLimits = Limits<Time>;

/// Whether `d` is a real date in minDate..maxDate.
[[nodiscard]] bool supported(const Date& d);

/// The date of exactly "YYYY-MM-DD"; nothing for another text or a date that doesn't exist (February 30th, year 0000).
[[nodiscard]] std::optional<Date> parseIsoDate(std::string_view text);
[[nodiscard]] std::string isoDate(const Date& d);
/// The time of exactly "HH:MM" or "HH:MM:SS", 00:00 to 23:59:59.
[[nodiscard]] std::optional<Time> parseIsoTime(std::string_view text);
/// "HH:MM", with `seconds` "HH:MM:SS".
[[nodiscard]] std::string isoTime(const Time& t, bool seconds);

/// `d` moved by `days`, stopping at minDate and maxDate.
[[nodiscard]] Date addDays(const Date& d, int days);
/// `d` moved by `months`, on the month's last day when it has no such day (January 31st and a month: February 28th or
/// 29th), stopping at minDate and maxDate.
[[nodiscard]] Date addMonths(const Date& d, int months);
[[nodiscard]] Month addMonths(const Month& m, int months);
[[nodiscard]] Month monthOf(const Date& d);
[[nodiscard]] Date firstDay(const Month& m);
[[nodiscard]] Date lastDay(const Month& m);
/// 0 (Sunday) to 6 (Saturday).
[[nodiscard]] int weekdayOf(const Date& d);

/// The rows and columns of a month's grid: six weeks, whatever the month, so a calendar keeps its height.
inline constexpr int weekRows = 6, weekDays = 7;
/// The day at `row`, `column` of the grid of `m`, whose weeks begin on `firstWeekday` (0: Sunday): the first row holds
/// the month's 1st, the cells around the month hold its neighbors' days. Nothing beyond minDate and maxDate.
[[nodiscard]] std::optional<Date> gridDay(const Month& m, int firstWeekday, int row, int column);
/// The day of `d`'s month as a calendar's cell shows it, "1" to "31" (a view of a constant: no text is made each frame);
/// `padded`: right-aligned in two characters, " 1" to "31".
[[nodiscard]] std::string_view dayLabel(const Date& d, bool padded = false);

/// How dates and times are written: names, order and the first day of the week.
struct Locale {
    std::array<std::string, 12> months{"January", "February", "March",     "April",   "May",      "June",
                                       "July",    "August",   "September", "October", "November", "December"};
    std::array<std::string, 12> monthsShort{"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    /// From Sunday, as Lua's os.date("*t").wday counts them.
    std::array<std::string, 7> weekdays{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    std::array<std::string, 7> weekdaysShort{"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    /// A calendar's column heads.
    std::array<std::string, 7> weekdaysNarrow{"S", "M", "T", "W", "T", "F", "S"};
    int firstDayOfWeek = 0;                ///< 0: Sunday
    std::string dateFormat = "MM/dd/yyyy"; ///< formatDate()'s pattern of a field
    std::string monthFormat = "MMMM yyyy"; ///< of a calendar's heading
    bool hour24 = false;
    std::string timeSeparator = ":";
    std::string am = "AM", pm = "PM";
    // The words the pickers show.
    std::string ok = "OK", cancel = "Cancel", clear = "Clear", goToToday = "Go to today", enterTime = "Enter time",
                hour = "Hour", minute = "Minute", second = "Second";

    friend bool operator==(const Locale&, const Locale&) = default;
};

/// `d` written by `pattern`: d, dd (the day), M, MM, MMM, MMMM (the month's number, short and full name), y, yy, yyyy
/// (the year), E, EEE, EEEE (the weekday's short and full name); text in 'single quotes' and any other character stay
/// as they are ('' is a quote).
[[nodiscard]] std::string formatDate(const Date& d, std::string_view pattern, const Locale& locale);
/// The date a user typed, read leniently in the order of `locale.dateFormat`: any separators, one or two digits, a
/// month's name (full, short, or its first three letters or more), without separators ("12072026"), without a year
/// (`today`'s) or with a two-digit one (in the 100 years up to 20 years after `today`); "YYYY-MM-DD" always works. What
/// formatDate() writes by that pattern is always read back (its date's year by the rules above). A word that is a
/// weekday's and a month's name ("mar" in Spanish) is what gives a date. Nothing when it isn't a date.
[[nodiscard]] std::optional<Date> parseDate(std::string_view text, const Locale& locale, const Date& today);
/// What to type for `pattern`, as a hint: "MM/DD/YYYY".
[[nodiscard]] std::string dateHint(std::string_view pattern);

/// "14:30" or "2:30 PM", with `seconds` "14:30:15", "2:30:15 PM".
[[nodiscard]] std::string formatTime(const Time& t, const Locale& locale, bool seconds);
/// The time a user typed: "14:30", "2:30 pm", "2 p.m.", "9", "930", "143015"; any separator. Without AM or PM it is
/// a 24-hour time, in a 12-hour locale too. Nothing when it isn't a time.
[[nodiscard]] std::optional<Time> parseTime(std::string_view typed, const Locale& locale);
/// The times a list offers: from `limits.min` (else midnight) every `stepMinutes` (1 to 1440) up to `limits.max`.
[[nodiscard]] std::vector<Time> timeOptions(const TimeLimits& limits, int stepMinutes);

/// A list of times' rows: timeOptions(), and for each time its label (formatTime()) and its name as a picker's part
/// (isoTime() without seconds).
struct TimeList {
    std::vector<Time> times;
    std::vector<std::string> labels, names;
};
/// timeOptions(limits, stepMinutes) with the rows' texts in `locale`, with `seconds` or without. Kept from the last call
/// while what it is made of is the same: an open time list asks for it on each frame, and a minute's step has 1440 rows.
/// Valid until the next call. Main thread only.
[[nodiscard]] const TimeList& timeList(const TimeLimits& limits, int stepMinutes, const Locale& locale, bool seconds);

} // namespace imlui::calendar

module :private;

namespace imlui::calendar {

namespace {

namespace chrono = std::chrono;

bool isDigit(char c) { return c >= '0' && c <= '9'; }
/// An ASCII letter, or a byte of a character outside ASCII.
bool isLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 0x80;
}

/// The value of text[at, at + count), all digits (9 at most).
std::optional<int> digits(std::string_view text, std::size_t at, std::size_t count) {
    if (at + count > text.size()) return std::nullopt;
    int v = 0;
    for (std::size_t i = at; i < at + count; ++i) {
        if (!isDigit(text[i])) return std::nullopt;
        v = v * 10 + (text[i] - '0');
    }
    return v;
}

Date make(int y, int m, int d) {
    return {chrono::year{y}, chrono::month{static_cast<unsigned>(m)}, chrono::day{static_cast<unsigned>(d)}};
}

std::optional<Date> checked(int y, int m, int d) {
    if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return std::nullopt;
    const Date date = make(y, m, d);
    return date.ok() ? std::optional{date} : std::nullopt;
}

int yearOf(const Date& d) { return static_cast<int>(d.year()); }
unsigned monthNumber(const Date& d) { return static_cast<unsigned>(d.month()); }
unsigned dayNumber(const Date& d) { return static_cast<unsigned>(d.day()); }

/// Writes `value` (0 or more) zero-padded into the `count` characters of `out` from `at`.
void putDigits(std::string& out, std::size_t at, int value, std::size_t count) {
    for (std::size_t i = at + count; i > at; --i) {
        out[i - 1] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
}

/// timeList()'s list, and what it was made of.
struct TimeListMemo {
    TimeLimits limits;
    int step = 0;
    bool seconds = false, hour24 = false;
    std::string separator, am, pm;
    bool made = false;
    TimeList list;
};
TimeListMemo timeListMemo;

std::string lower(std::string_view s) {
    std::string out{s};
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

/// `s` in lower case, without the dots around an abbreviation ("p.m." and "pm" are the same).
std::string folded(std::string_view s) {
    std::string out = lower(s);
    std::erase(out, '.');
    return out;
}

/// The code points of `s` (valid or not), at least.
std::size_t codePoints(std::string_view s) {
    return static_cast<std::size_t>(
        std::ranges::count_if(s, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

/// A pattern's pieces: a run of one pattern letter (`letter`, `count`), or literal text.
struct Piece {
    char letter = 0;
    std::size_t count = 0;
    std::string text;
};

std::vector<Piece> piecesOf(std::string_view pattern) {
    std::vector<Piece> out;
    const auto literal = [&](std::string_view s) {
        if (out.empty() || out.back().letter != 0) out.push_back({});
        out.back().text += s;
    };
    for (std::size_t i = 0; i < pattern.size();) {
        const char c = pattern[i];
        if (c == '\'') {
            if (i + 1 < pattern.size() && pattern[i + 1] == '\'') {
                literal("'");
                i += 2;
                continue;
            }
            for (++i; i < pattern.size(); ++i) {
                if (pattern[i] != '\'') {
                    literal(pattern.substr(i, 1));
                } else if (i + 1 < pattern.size() && pattern[i + 1] == '\'') {
                    literal("'");
                    ++i;
                } else {
                    break;
                }
            }
            ++i; // the closing quote (or the end, left open)
        } else if (c == 'd' || c == 'M' || c == 'y' || c == 'E') {
            std::size_t n = i;
            while (n < pattern.size() && pattern[n] == c)
                ++n;
            out.push_back({.letter = c, .count = n - i, .text = {}});
            i = n;
        } else {
            literal(pattern.substr(i, 1));
            ++i;
        }
    }
    return out;
}

/// A typed text's pieces: its runs of digits and of letters (dots inside and after a word belong to it).
struct Token {
    bool number = false;
    std::string_view text;
};

std::vector<Token> tokensOf(std::string_view text) {
    std::vector<Token> out;
    for (std::size_t i = 0; i < text.size();) {
        std::size_t n = i;
        if (isDigit(text[i])) {
            while (n < text.size() && isDigit(text[n]))
                ++n;
            out.push_back({true, text.substr(i, n - i)});
        } else if (isLetter(text[i])) {
            while (n < text.size() && (isLetter(text[n]) || text[n] == '.'))
                ++n;
            out.push_back({false, text.substr(i, n - i)});
        } else {
            ++n;
        }
        i = n;
    }
    return out;
}

/// The month (1 to 12) `word` names: one's full or short name, or the beginning of exactly one full name, three
/// characters at least.
std::optional<int> monthNamed(std::string_view word, const Locale& locale) {
    const std::string w = folded(word);
    if (w.empty()) return std::nullopt;
    std::optional<int> found;
    int prefixes = 0;
    for (std::size_t i = 0; i < 12; ++i) {
        const std::string full = folded(locale.months[i]);
        if (w == full || w == folded(locale.monthsShort[i])) return static_cast<int>(i) + 1;
        if (codePoints(w) >= 3 && full.starts_with(w)) {
            found = static_cast<int>(i) + 1;
            ++prefixes;
        }
    }
    return prefixes == 1 ? found : std::nullopt;
}

/// The order of the day, the month and the year in `pattern` ("dMy"), each once, the ones it lacks at the end.
std::string orderOf(const std::vector<Piece>& pieces) {
    std::string order;
    for (const Piece& p : pieces)
        if (p.letter != 0 && p.letter != 'E' && !order.contains(p.letter)) order += p.letter;
    for (const char c : {'y', 'M', 'd'})
        if (!order.contains(c)) order += c;
    return order;
}

/// The year of `text` (1, 2 or 4 digits), a short one in the 100 years up to 20 after `today`; near the calendar's ends
/// those 100 years are the first or the last 100 it has (in 9990 "05" is 9905, not 10005).
std::optional<int> typedYear(std::string_view text, const Date& today) {
    if (text.size() == 3 || text.size() > 4) return std::nullopt;
    const std::optional<int> v = digits(text, 0, text.size());
    if (!v) return std::nullopt;
    if (text.size() == 4) return v;
    const int last = yearOf(today) + 20;
    int y = last - last % 100 + *v;
    if (y > last) y -= 100;
    if (y > yearOf(maxDate)) y -= 100;
    if (y < yearOf(minDate)) y += 100;
    return y;
}

std::string written(const Date& d, const std::vector<Piece>& pieces, const Locale& locale) {
    std::string out;
    const std::size_t month = monthNumber(d) - 1, weekday = static_cast<std::size_t>(weekdayOf(d));
    for (const Piece& p : pieces) {
        switch (p.letter) {
        case 'd': out += p.count >= 2 ? std::format("{:02}", dayNumber(d)) : std::format("{}", dayNumber(d)); break;
        case 'M':
            if (p.count >= 4)
                out += locale.months[month];
            else if (p.count == 3)
                out += locale.monthsShort[month];
            else
                out += p.count == 2 ? std::format("{:02}", month + 1) : std::format("{}", month + 1);
            break;
        case 'y':
            if (p.count == 2)
                out += std::format("{:02}", yearOf(d) % 100);
            else
                out += p.count >= 3 ? std::format("{:04}", yearOf(d)) : std::format("{}", yearOf(d));
            break;
        case 'E': out += p.count >= 4 ? locale.weekdays[weekday] : locale.weekdaysShort[weekday]; break;
        default: out += p.text; break;
        }
    }
    return out;
}

/// The date whose written() text `text` is: the names in it may hold anything (digits: "Tháng 3"), which its words and
/// `numbers` alone don't tell.
std::optional<Date> dateWritten(std::string_view text, const std::vector<std::string_view>& numbers,
                                const std::vector<Piece>& pieces, const Locale& locale, const Date& today) {
    // The date's three, and one in each name and in the pattern's own text: a pasted page isn't tried for each of its.
    constexpr std::size_t maxNumbers = 6;
    const auto has = [&](char letter) { return std::ranges::contains(pieces, letter, &Piece::letter); };
    if (numbers.size() > maxNumbers || !has('d') || !has('M')) return std::nullopt;
    std::vector<int> years;
    if (has('y')) {
        for (const std::string_view n : numbers)
            if (const auto y = typedYear(n, today); y && checked(*y, 1, 1)) years.push_back(*y);
    } else {
        years.push_back(yearOf(today));
    }
    for (int d = 1; d <= 31; ++d) {
        if (!text.contains(std::format("{}", d))) continue;
        for (const int y : years)
            for (int m = 1; m <= 12; ++m)
                if (const auto date = checked(y, m, d); date && written(*date, pieces, locale) == text) return date;
    }
    return std::nullopt;
}

/// The date of the typed `numbers` in the pattern's order, and of the month a word named, if any.
std::optional<Date> dateTyped(std::vector<std::string_view> numbers, std::optional<int> month,
                              const std::vector<Piece>& pieces, const Date& today) {
    std::string order = orderOf(pieces);
    if (month) std::erase(order, 'M');

    // One number of 8 (or 6) digits holds all three, in their order.
    std::array<std::string_view, 3> parts;
    if (!month && numbers.size() == 1 && (numbers[0].size() == 8 || numbers[0].size() == 6)) {
        std::size_t at = 0;
        const std::size_t yearDigits = numbers[0].size() - 4;
        const std::string_view all = numbers[0];
        numbers.clear();
        for (std::size_t i = 0; i < 3; ++i) {
            const std::size_t n = order[i] == 'y' ? yearDigits : 2;
            parts[i] = all.substr(at, n);
            at += n;
        }
        numbers.assign(parts.begin(), parts.end());
    }
    if (numbers.size() + 1 == order.size()) std::erase(order, 'y'); // no year typed
    if (numbers.size() != order.size()) return std::nullopt;
    // The year first, whatever the locale: "2026-12-07".
    if (numbers.size() == 3 && numbers[0].size() == 4) order = "yMd";

    int y = yearOf(today), d = 0;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        std::optional<int> v;
        if (order[i] == 'y')
            v = typedYear(numbers[i], today);
        else if (numbers[i].size() <= 2)
            v = digits(numbers[i], 0, numbers[i].size());
        if (!v) return std::nullopt;
        (order[i] == 'y' ? y : order[i] == 'M' ? month.emplace(0) : d) = *v;
    }
    return checked(y, month.value_or(0), d);
}

} // namespace

bool supported(const Date& d) { return d.ok() && minDate <= d && d <= maxDate; }

std::optional<Date> parseIsoDate(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;
    const auto y = digits(text, 0, 4), m = digits(text, 5, 2), d = digits(text, 8, 2);
    if (!y || !m || !d) return std::nullopt;
    return checked(*y, *m, *d);
}

// Written digit by digit, not by std::format: a calendar names each day it shows so (its parts), on each frame.
std::string isoDate(const Date& d) {
    const int y = yearOf(d);
    const unsigned m = monthNumber(d), day = dayNumber(d);
    if (y < 0 || y > 9999 || m > 99 || day > 99) return std::format("{:04}-{:02}-{:02}", y, m, day); // not a date
    std::string out(10, '-');
    putDigits(out, 0, y, 4);
    putDigits(out, 5, static_cast<int>(m), 2);
    putDigits(out, 8, static_cast<int>(day), 2);
    return out;
}

std::optional<Time> parseIsoTime(std::string_view text) {
    if ((text.size() != 5 && text.size() != 8) || text[2] != ':' || (text.size() == 8 && text[5] != ':'))
        return std::nullopt;
    const auto h = digits(text, 0, 2), m = digits(text, 3, 2);
    const auto s = text.size() == 8 ? digits(text, 6, 2) : std::optional{0};
    if (!h || !m || !s) return std::nullopt;
    const Time t{*h, *m, *s};
    return t.ok() ? std::optional{t} : std::nullopt;
}

std::string isoTime(const Time& t, bool seconds) {
    const auto twoDigits = [](int v) { return v >= 0 && v <= 99; };
    if (!twoDigits(t.hour) || !twoDigits(t.minute) || !twoDigits(t.second)) // not a time
        return seconds ? std::format("{:02}:{:02}:{:02}", t.hour, t.minute, t.second)
                       : std::format("{:02}:{:02}", t.hour, t.minute);
    std::string out(seconds ? std::size_t{8} : std::size_t{5}, ':');
    putDigits(out, 0, t.hour, 2);
    putDigits(out, 3, t.minute, 2);
    if (seconds) putDigits(out, 6, t.second, 2);
    return out;
}

Date addDays(const Date& d, int days) {
    const auto lo = chrono::sys_days{minDate}.time_since_epoch().count();
    const auto hi = chrono::sys_days{maxDate}.time_since_epoch().count();
    const long long n = static_cast<long long>(chrono::sys_days{d}.time_since_epoch().count()) + days;
    return Date{chrono::sys_days{
        chrono::days{static_cast<int>(std::clamp(n, static_cast<long long>(lo), static_cast<long long>(hi)))}}};
}

Month addMonths(const Month& m, int months) {
    const long long n = static_cast<long long>(static_cast<int>(m.year())) * 12 +
                        static_cast<long long>(static_cast<unsigned>(m.month())) - 1 + months;
    const long long at = std::clamp(n, 12LL, 9999LL * 12 + 11);
    return {chrono::year{static_cast<int>(at / 12)}, chrono::month{static_cast<unsigned>(at % 12) + 1}};
}

Date addMonths(const Date& d, int months) {
    const Month m = addMonths(monthOf(d), months);
    return {m.year(), m.month(), std::min(d.day(), lastDay(m).day())};
}

Month monthOf(const Date& d) { return {d.year(), d.month()}; }
Date firstDay(const Month& m) { return {m.year(), m.month(), chrono::day{1}}; }
Date lastDay(const Month& m) { return Date{chrono::year_month_day_last{m.year(), chrono::month_day_last{m.month()}}}; }

int weekdayOf(const Date& d) { return static_cast<int>(chrono::weekday{chrono::sys_days{d}}.c_encoding()); }

std::optional<Date> gridDay(const Month& m, int firstWeekday, int row, int column) {
    const Date first = firstDay(m);
    const int lead = (weekdayOf(first) - firstWeekday % weekDays + weekDays) % weekDays;
    const Date d{chrono::sys_days{first} + chrono::days{row * weekDays + column - lead}};
    return supported(d) ? std::optional{d} : std::nullopt;
}

std::string_view dayLabel(const Date& d, bool padded) {
    // Two characters a day, a space for the tens below the 10th.
    constexpr std::string_view days = " 1 2 3 4 5 6 7 8 9"
                                      "10111213141516171819"
                                      "20212223242526272829"
                                      "3031";
    const unsigned day = dayNumber(d);
    if (day < 1 || day > 31) return {};
    const std::string_view two = days.substr((day - 1) * 2, 2);
    return padded || day >= 10 ? two : two.substr(1);
}

std::string formatDate(const Date& d, std::string_view pattern, const Locale& locale) {
    return written(d, piecesOf(pattern), locale);
}

std::string dateHint(std::string_view pattern) {
    std::string out;
    for (const Piece& p : piecesOf(pattern)) {
        if (p.letter == 0)
            out += p.text;
        else
            out.append(p.count,
                       p.letter >= 'a' && p.letter <= 'z' ? static_cast<char>(p.letter - 'a' + 'A') : p.letter);
    }
    return out;
}

std::optional<Date> parseDate(std::string_view text, const Locale& locale, const Date& today) {
    const std::vector<Piece> pieces = piecesOf(locale.dateFormat);

    // The words: a month's name, or ones that say nothing (a weekday's, the pattern's own text).
    const auto ignored = [&](std::string_view word) {
        const auto in = [w = folded(word)](std::string_view name) {
            return std::ranges::any_of(tokensOf(name), [&](const Token& t) { return folded(t.text) == w; });
        };
        return std::ranges::any_of(locale.weekdays, in) || std::ranges::any_of(locale.weekdaysShort, in) ||
               std::ranges::any_of(pieces, [&](const Piece& p) { return p.letter == 0 && in(p.text); });
    };
    std::optional<int> month, maybe; // `maybe`: named by a word that may be a weekday too
    bool words = true;               // each is one of these, and one month is named at most
    std::vector<std::string_view> numbers;
    for (const Token& t : tokensOf(text)) {
        if (t.number) {
            numbers.push_back(t.text);
            continue;
        }
        const std::optional<int> named = monthNamed(t.text, locale);
        if (ignored(t.text)) {
            if (!maybe) maybe = named;
        } else {
            words = words && named && !month;
            month = named;
        }
    }
    std::optional<Date> date;
    if (words && (month || !maybe)) {
        date = dateTyped(numbers, month, pieces, today);
    } else if (words) {
        // The weekday first only where the pattern has one, and the month as a number.
        const bool weekday = std::ranges::contains(pieces, 'E', &Piece::letter) &&
                             std::ranges::any_of(pieces, [](const Piece& p) { return p.letter == 'M' && p.count < 3; });
        date = dateTyped(numbers, weekday ? std::nullopt : maybe, pieces, today);
        if (!date) date = dateTyped(numbers, weekday ? maybe : std::nullopt, pieces, today);
    }
    if (date && written(*date, pieces, locale) == text) return date;
    const std::optional<Date> exact = dateWritten(text, numbers, pieces, locale, today);
    return exact ? exact : date;
}

std::string formatTime(const Time& t, const Locale& locale, bool seconds) {
    const std::string& sep = locale.timeSeparator;
    const int h12 = t.hour % 12 == 0 ? 12 : t.hour % 12;
    std::string out = locale.hour24 ? std::format("{:02}", t.hour) : std::format("{}", h12);
    out += std::format("{}{:02}", sep, t.minute);
    if (seconds) out += std::format("{}{:02}", sep, t.second);
    if (!locale.hour24) out += " " + (t.hour < 12 ? locale.am : locale.pm);
    return out;
}

std::optional<Time> parseTime(std::string_view typed, const Locale& locale) {
    std::string text{typed};
    std::optional<bool> pm;
    std::vector<std::string_view> numbers;
    // The locale's AM and PM may be several words: taken off first.
    const auto takeOff = [&](const std::string& mark, bool isPm) {
        if (pm || mark.empty()) return;
        const std::size_t at = lower(text).find(lower(mark));
        if (at == std::string::npos) return;
        // Not in the middle of another word.
        const std::size_t end = at + mark.size();
        if ((at > 0 && isLetter(text[at - 1])) || (end < text.size() && isLetter(text[end]))) return;
        pm = isPm;
        text.replace(at, mark.size(), " ");
    };
    takeOff(locale.am, false);
    takeOff(locale.pm, true);
    for (const Token& t : tokensOf(text)) {
        if (t.number) {
            numbers.push_back(t.text);
            continue;
        }
        const std::string w = folded(t.text);
        if (std::ranges::any_of(tokensOf(locale.timeSeparator), [&](const Token& s) { return folded(s.text) == w; }))
            continue; // "14 h 30"
        const bool isAm = w == "am" || w == "a", isPm = w == "pm" || w == "p";
        if (pm || (!isAm && !isPm)) return std::nullopt;
        pm = isPm;
    }
    // One number of 3 to 6 digits: the last pairs are the minutes (and the seconds).
    std::array<std::string_view, 3> parts;
    if (numbers.size() == 1 && numbers[0].size() >= 3) {
        const std::string_view all = numbers[0];
        if (all.size() > 6) return std::nullopt;
        const std::size_t hourDigits = all.size() % 2 == 0 ? 2 : 1;
        std::size_t n = 0;
        for (std::size_t at = 0; at < all.size(); at += n == 1 ? hourDigits : 2)
            parts[n++] = all.substr(at, at == 0 ? hourDigits : 2);
        numbers.assign(parts.begin(), parts.begin() + static_cast<std::ptrdiff_t>(n));
    }
    if (numbers.empty() || numbers.size() > 3) return std::nullopt;
    std::array<int, 3> v{};
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (numbers[i].size() > 2) return std::nullopt;
        v[i] = digits(numbers[i], 0, numbers[i].size()).value_or(0);
    }
    if (pm) {
        if (v[0] < 1 || v[0] > 12) return std::nullopt;
        v[0] = v[0] % 12 + (*pm ? 12 : 0);
    }
    const Time t{v[0], v[1], v[2]};
    return t.ok() ? std::optional{t} : std::nullopt;
}

std::vector<Time> timeOptions(const TimeLimits& limits, int stepMinutes) {
    std::vector<Time> out;
    if (limits.empty()) return out;
    const int step = std::clamp(stepMinutes, 1, 24 * 60) * 60;
    const int last = limits.max ? limits.max->seconds() : 24 * 3600 - 1;
    for (int s = limits.min ? limits.min->seconds() : 0; s <= last; s += step)
        out.push_back({s / 3600, s / 60 % 60, s % 60});
    return out;
}

const TimeList& timeList(const TimeLimits& limits, int stepMinutes, const Locale& locale, bool seconds) {
    const int step = std::clamp(stepMinutes, 1, 24 * 60);
    TimeListMemo& m = timeListMemo;
    // What formatTime() reads of the locale.
    if (m.made && m.limits == limits && m.step == step && m.seconds == seconds && m.hour24 == locale.hour24 &&
        m.separator == locale.timeSeparator && m.am == locale.am && m.pm == locale.pm)
        return m.list;
    m.limits = limits;
    m.step = step;
    m.seconds = seconds;
    m.hour24 = locale.hour24;
    m.separator = locale.timeSeparator;
    m.am = locale.am;
    m.pm = locale.pm;
    m.made = true;
    TimeList& list = m.list;
    list.times = timeOptions(limits, step);
    list.labels.clear();
    list.names.clear();
    list.labels.reserve(list.times.size());
    list.names.reserve(list.times.size());
    for (const Time& t : list.times) {
        list.labels.push_back(formatTime(t, locale, seconds));
        list.names.push_back(isoTime(t, false));
    }
    return m.list;
}

} // namespace imlui::calendar
