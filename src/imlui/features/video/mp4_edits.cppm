// When the first picture and the first sound of an MP4 (or QuickTime) file are due, by the file's edit lists: what
// Media Foundation leaves out (imlui.features.video.platform on Windows). Encoders write one in most files: a video
// with B-frames stores its first picture some pictures late, and an AAC track starts with a packet that only primes the
// codec; the edit list says how much of it comes before 0. And which of its sounds plays unless another is wanted,
// which Media Foundation doesn't tell either, nor does Android's extractor.
//
// It reads a few hundred bytes: the headers of the boxes on the way (moov, trak, mdia, stbl) and the first entries of
// the tables. The file may be damaged or made to do harm: every size is held to the box around it, the boxes looked at
// are counted, and nothing is read or allocated by a number of the file's.
export module imlui.features.video.mp4_edits;

import std;

export namespace imlui::video {

/// When a track's first sample is due, seconds; negative when the file starts within the track. nullopt for a track
/// that isn't there, has no edit list, or whose samples aren't in the file's index (a fragmented file).
struct Mp4Starts {
    std::optional<double> video{};               ///< the first track of pictures
    std::vector<std::optional<double>> sounds{}; ///< every track of sound, in the file's order
    std::optional<std::size_t> defaultSound{};   ///< the first of them that the file has switched on
};

/// Fills `out` with the file's bytes from `offset` on; false when it can't.
using Mp4Read = std::function<bool(std::uint64_t offset, std::span<std::uint8_t> out)>;

enum class Mp4Index {
    Anywhere,
    BeforeMedia ///< not looked for behind the pictures and sounds: far away on a server
};

/// Nothing for what isn't an MP4, or one that is damaged.
[[nodiscard]] Mp4Starts mp4Starts(std::uint64_t fileSize, const Mp4Read& read, Mp4Index index = Mp4Index::Anywhere);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// Boxes looked at in one file, tracks and all: a real one has some tens.
constexpr int mostBoxes = 2000;
/// Samples whose times are looked at for the earliest: B-frames are out of order by 16 at most.
constexpr std::uint32_t mostReordered = 32;
constexpr std::uint32_t mostEdits = 16;

constexpr std::uint32_t boxType(std::string_view name) {
    std::uint32_t type = 0;
    for (const char c : name)
        type = type << 8 | static_cast<std::uint8_t>(c);
    return type;
}

/// What is inside a box, from `at` to `end` in the file.
struct Mp4Box {
    std::uint32_t type = 0;
    std::uint64_t at = 0;
    std::uint64_t end = 0;
};

class Mp4Walker {
public:
    Mp4Walker(std::uint64_t size, const Mp4Read& read) : m_size{size}, m_read{&read} {}

    [[nodiscard]] Mp4Starts starts(Mp4Index index);

private:
    struct Track {
        std::uint32_t kind = 0;
        bool enabled = false;
        std::optional<double> start{};
    };
    /// The box at `at` of what goes to `end`; nullopt at its end, for a size that can't be, or after too many.
    [[nodiscard]] std::optional<Mp4Box> boxAt(std::uint64_t at, std::uint64_t end);
    [[nodiscard]] std::optional<Mp4Box> child(const Mp4Box& in, std::string_view name);
    /// `count` bytes from `at` on, all inside `in`.
    template <std::size_t count>
    [[nodiscard]] std::optional<std::array<std::uint8_t, count>> bytes(const Mp4Box& in, std::uint64_t at) const;
    /// The time scale of an mvhd or an mdhd; 0 when there is none.
    [[nodiscard]] std::uint32_t timeScale(const Mp4Box& header) const;
    [[nodiscard]] Track track(const Mp4Box& trak, std::uint32_t movieScale);
    /// The earliest time of a track's first samples, in its own scale.
    [[nodiscard]] std::optional<std::int64_t> firstTime(const Mp4Box& table);

    std::uint64_t m_size;
    const Mp4Read* m_read;
    int m_boxes = 0;
};

template <std::size_t from, std::size_t count, std::size_t size>
std::uint64_t bigEndian(const std::array<std::uint8_t, size>& bytes) {
    static_assert(from + count <= size);
    std::uint64_t value = 0;
    for (std::size_t i = from; i < from + count; ++i)
        value = value << 8 | bytes[i];
    return value;
}
template <std::size_t from, std::size_t size>
std::uint32_t number32(const std::array<std::uint8_t, size>& bytes) {
    return static_cast<std::uint32_t>(bigEndian<from, 4>(bytes));
}

template <std::size_t count>
std::optional<std::array<std::uint8_t, count>> Mp4Walker::bytes(const Mp4Box& in, std::uint64_t at) const {
    if (at < in.at || at > in.end || in.end - at < count) return std::nullopt;
    std::array<std::uint8_t, count> out{};
    if (!(*m_read)(at, out)) return std::nullopt;
    return out;
}

std::optional<Mp4Box> Mp4Walker::boxAt(std::uint64_t at, std::uint64_t end) {
    const Mp4Box around{.at = at, .end = end};
    constexpr std::uint64_t shortHeader = 8;
    constexpr std::uint64_t longHeader = 16;
    if (++m_boxes > mostBoxes) return std::nullopt;
    const auto header = bytes<shortHeader>(around, at);
    if (!header) return std::nullopt;
    std::uint64_t size = number32<0>(*header);
    std::uint64_t taken = shortHeader;
    if (size == 1) {
        const auto wide = bytes<8>(around, at + shortHeader);
        if (!wide) return std::nullopt;
        size = bigEndian<0, 8>(*wide);
        taken = longHeader;
    } else if (size == 0) {
        size = end - at; // to the end
    }
    if (size < taken || size > end - at) return std::nullopt;
    return Mp4Box{.type = number32<4>(*header), .at = at + taken, .end = at + size};
}

std::optional<Mp4Box> Mp4Walker::child(const Mp4Box& in, std::string_view name) {
    const std::uint32_t wanted = boxType(name);
    for (std::uint64_t at = in.at; at < in.end;) {
        const auto box = boxAt(at, in.end);
        if (!box || box->type == wanted) return box;
        at = box->end;
    }
    return std::nullopt;
}

std::uint32_t Mp4Walker::timeScale(const Mp4Box& header) const {
    // Version and flags, then two dates, of 8 bytes each in version 1.
    const auto version = bytes<1>(header, header.at);
    if (!version) return 0;
    const auto scale = bytes<4>(header, header.at + ((*version)[0] == 1 ? 20 : 12));
    return scale ? number32<0>(*scale) : 0;
}

std::optional<std::int64_t> Mp4Walker::firstTime(const Mp4Box& table) {
    const auto durations = child(table, "stts"); // runs of samples: how many, each how long
    if (!durations) return std::nullopt;
    const auto offsets = child(table, "ctts"); // runs too: how much later than it is decoded a sample is shown
    struct Runs {
        const Mp4Walker* walker;
        Mp4Box box;
        std::uint64_t at;
        std::uint32_t left = 0; ///< runs
        std::uint32_t samples = 0;
        std::int64_t value = 0;

        /// Of the next sample; nullopt after the last.
        std::optional<std::int64_t> next() {
            for (std::uint32_t empty = 0; samples == 0; ++empty) {
                if (left == 0 || empty == mostReordered) return std::nullopt;
                const auto run = walker->bytes<8>(box, at);
                if (!run) return std::nullopt;
                at += 8;
                --left;
                samples = number32<0>(*run);
                value = static_cast<std::int32_t>(number32<4>(*run)); // signed also where the version says it isn't
            }
            --samples;
            return value;
        }
    };
    const auto runsOf = [&](const Mp4Box& box) -> std::optional<Runs> {
        const auto head = bytes<8>(box, box.at); // version and flags, count
        if (!head) return std::nullopt;
        return Runs{.walker = this, .box = box, .at = box.at + 8, .left = number32<4>(*head)};
    };
    auto lengths = runsOf(*durations);
    std::optional<Runs> later = offsets ? runsOf(*offsets) : std::nullopt;
    if (!lengths) return std::nullopt;
    std::optional<std::int64_t> earliest;
    std::int64_t decoded = 0;
    for (std::uint32_t i = 0; i < mostReordered; ++i) {
        const auto length = lengths->next();
        if (!length) break;
        const std::int64_t shown = decoded + (later ? later->next().value_or(0) : 0);
        earliest = std::min(earliest.value_or(shown), shown);
        decoded += *length;
    }
    return earliest;
}

Mp4Walker::Track Mp4Walker::track(const Mp4Box& trak, std::uint32_t movieScale) {
    Track found;
    const auto media = child(trak, "mdia");
    const auto handler = media ? child(*media, "hdlr") : std::nullopt;
    const auto kind = handler ? bytes<12>(*handler, handler->at) : std::nullopt;
    if (!kind) return found;
    found.kind = number32<8>(*kind);
    const auto about = child(trak, "tkhd");
    const auto flags = about ? bytes<4>(*about, about->at) : std::nullopt;
    found.enabled = flags && ((*flags)[3] & 1) != 0;

    const auto header = child(*media, "mdhd");
    const std::uint32_t scale = header ? timeScale(*header) : 0;
    const auto edits = child(trak, "edts");
    const auto list = edits ? child(*edits, "elst") : std::nullopt;
    const auto listHead = list ? bytes<8>(*list, list->at) : std::nullopt;
    if (!listHead || scale == 0 || movieScale == 0) return found;
    const auto index = child(*media, "minf");
    const auto table = index ? child(*index, "stbl") : std::nullopt;
    const auto first = table ? firstTime(*table) : std::nullopt;
    if (!first) return found;

    // Empty edits hold the track back; the first other one says which of its times is due then.
    const bool wide = (*listHead)[0] == 1;
    const std::uint32_t count = std::min(number32<4>(*listHead), mostEdits);
    double waits = 0;
    std::uint64_t at = list->at + 8;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint64_t length = 0;
        std::int64_t from = 0;
        if (wide) {
            const auto edit = bytes<20>(*list, at);
            if (!edit) return found;
            length = bigEndian<0, 8>(*edit);
            from = static_cast<std::int64_t>(bigEndian<8, 8>(*edit));
        } else {
            const auto edit = bytes<12>(*list, at);
            if (!edit) return found;
            length = number32<0>(*edit);
            from = static_cast<std::int32_t>(number32<4>(*edit));
        }
        at += wide ? 20 : 12;
        if (from >= 0) {
            found.start = waits + (static_cast<double>(*first) - static_cast<double>(from)) / scale;
            return found;
        }
        waits += static_cast<double>(length) / movieScale;
    }
    return found;
}

Mp4Starts Mp4Walker::starts(Mp4Index index) {
    Mp4Starts starts;
    std::optional<Mp4Box> movie;
    for (std::uint64_t at = 0; at < m_size && !movie;) {
        const auto box = boxAt(at, m_size);
        if (!box || (box->type == boxType("mdat") && index == Mp4Index::BeforeMedia)) return starts;
        // The first box of every MP4, and QuickTime's older ones without it.
        constexpr std::array firsts{boxType("ftyp"), boxType("moov"), boxType("mdat"),
                                    boxType("wide"), boxType("free"), boxType("skip")};
        if (at == 0 && !std::ranges::contains(firsts, box->type)) return starts;
        if (box->type == boxType("moov")) movie = box;
        at = box->end;
    }
    if (!movie) return starts;
    const auto header = child(*movie, "mvhd");
    const std::uint32_t scale = header ? timeScale(*header) : 0;
    bool video = false;
    for (std::uint64_t at = movie->at; at < movie->end;) {
        const auto box = boxAt(at, movie->end);
        if (!box) break;
        at = box->end;
        if (box->type != boxType("trak")) continue;
        const Track found = track(*box, scale);
        if (found.kind == boxType("vide") && !std::exchange(video, true)) starts.video = found.start;
        if (found.kind != boxType("soun")) continue;
        if (found.enabled && !starts.defaultSound) starts.defaultSound = starts.sounds.size();
        starts.sounds.push_back(found.start);
    }
    return starts;
}

} // namespace

Mp4Starts mp4Starts(std::uint64_t fileSize, const Mp4Read& read, Mp4Index index) {
    return Mp4Walker{fileSize, read}.starts(index);
}

} // namespace imlui::video
