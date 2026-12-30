// The metadata a photo's file has: EXIF, a small TIFF file inside a JPEG or a PNG (imlui.features.video.picture puts it
// there). It says when the photo was taken and that it is upright, and nothing of the camera, the app or the place.
// What imlui reads of it, the orientation, is imlui.image.decode's.
export module imlui.features.video.exif;

import std;

import imlui.platform.log_output;

export namespace imlui::video {

/// How far this device's local time is ahead of UTC at `time`.
[[nodiscard]] std::chrono::minutes localOffset(std::chrono::system_clock::time_point time);

/// The TIFF bytes for a photo taken at `taken`, where the clocks are `offset` ahead of UTC: Orientation 1, DateTime and
/// DateTimeOriginal in that local time, their offsets and milliseconds. Empty for a year EXIF can't say.
[[nodiscard]] std::string exifData(std::chrono::system_clock::time_point taken, std::chrono::minutes offset);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

// Where the directories and their longer values stand, each at an even place.
constexpr std::size_t firstDirectory = 8;
constexpr std::size_t dateTime = firstDirectory + 2 + 3 * 12 + 4;
constexpr std::size_t photoDirectory = dateTime + 20;
constexpr std::size_t dateTimeOriginal = photoDirectory + 2 + 6 * 12 + 4;
constexpr std::size_t offsetTime = dateTimeOriginal + 20;
constexpr std::size_t offsetTimeOriginal = offsetTime + 8;
constexpr std::size_t blockSize = offsetTimeOriginal + 8;
// And the values that stand in their fields.
constexpr std::size_t subSecTime = photoDirectory + 2 + 4 * 12 + 8;
constexpr std::size_t subSecTimeOriginal = subSecTime + 12;

/// Every photo's block, but for its times: zeros. Filled in, it needs no code that puts one together.
constexpr std::array<char, blockSize> emptyBlock = [] {
    constexpr std::uint32_t ascii = 2, shortNumber = 3, longNumber = 4, undefined = 7;
    std::array<char, blockSize> block{};
    std::size_t at = 0;
    const auto number = [&](std::size_t value, int bytes) { // little-endian
        for (; bytes > 0; --bytes, value >>= 8U)
            block[at++] = static_cast<char>(value & 0xFFU);
    };
    const auto field = [&](std::uint32_t tag, std::uint32_t type, std::size_t count, std::size_t value) {
        number(tag, 2);
        number(type, 2);
        number(count, 4);
        number(value, 4); // or its place
    };
    number(0x002A'4949, 4); // "II", 42
    number(firstDirectory, 4);
    number(3, 2);
    field(0x0112, shortNumber, 1, 1);             // Orientation: upright
    field(0x0132, ascii, 20, dateTime);           // DateTime
    field(0x8769, longNumber, 1, photoDirectory); // the photo's own directory
    at = photoDirectory;
    number(6, 2);
    field(0x9000, undefined, 4, 0x3233'3230);    // ExifVersion: "0232"
    field(0x9003, ascii, 20, dateTimeOriginal);  // DateTimeOriginal
    field(0x9010, ascii, 7, offsetTime);         // OffsetTime
    field(0x9011, ascii, 7, offsetTimeOriginal); // OffsetTimeOriginal
    field(0x9290, ascii, 4, 0);                  // SubSecTime
    field(0x9291, ascii, 4, 0);                  // SubSecTimeOriginal
    return block;
}();

/// Writes `value` in `count` digits at `to`, and gives the place after them.
char* digits(char* to, long long value, int count) {
    for (int i = count; i > 0; value /= 10)
        to[--i] = static_cast<char>('0' + value % 10);
    return to + count;
}

} // namespace

std::chrono::minutes localOffset(std::chrono::system_clock::time_point time) {
    namespace chrono = std::chrono;
    const auto seconds = chrono::floor<chrono::seconds>(time);
    const std::tm local = platform::localTime(chrono::system_clock::to_time_t(seconds));
    if (local.tm_mday == 0) return {}; // the system doesn't know it for that time
    const chrono::sys_days day = chrono::year{local.tm_year + 1900} /
                                 chrono::month{static_cast<unsigned>(local.tm_mon + 1)} /
                                 chrono::day{static_cast<unsigned>(local.tm_mday)};
    const auto asUtc =
        day + chrono::hours{local.tm_hour} + chrono::minutes{local.tm_min} + chrono::seconds{local.tm_sec};
    return chrono::round<chrono::minutes>(asUtc - seconds);
}

std::string exifData(std::chrono::system_clock::time_point taken, std::chrono::minutes offset) {
    namespace chrono = std::chrono;
    const auto local = chrono::floor<chrono::milliseconds>(taken) + offset;
    const auto day = chrono::floor<chrono::days>(local);
    const chrono::year_month_day date{day};
    const chrono::hh_mm_ss time{local - day};
    const int year = static_cast<int>(date.year());
    if (year < 1 || year > 9999) return {};
    std::string block{emptyBlock.begin(), emptyBlock.end()};
    for (const std::size_t place : {dateTime, dateTimeOriginal}) {
        char* to = digits(&block[place], year, 4);
        const auto part = [&](char before, long long value) {
            *to++ = before;
            to = digits(to, value, 2);
        };
        part(':', static_cast<unsigned>(date.month()));
        part(':', static_cast<unsigned>(date.day()));
        part(' ', time.hours().count());
        part(':', time.minutes().count());
        part(':', time.seconds().count());
    }
    const auto ahead = std::abs(offset.count());
    for (const std::size_t place : {offsetTime, offsetTimeOriginal}) {
        block[place] = offset.count() < 0 ? '-' : '+';
        *digits(&block[place + 1], ahead / 60, 2) = ':';
        digits(&block[place + 4], ahead % 60, 2);
    }
    for (const std::size_t place : {subSecTime, subSecTimeOriginal})
        digits(&block[place], time.subseconds().count(), 3);
    return block;
}

} // namespace imlui::video
