// Reads the file a Video's `subtitles` names. Any thread, not the main one: the file may be on a slow drive.
module;

#if defined(__ANDROID__)
#include <SDL3/SDL.h> // what a content:// address names
#endif

export module imlui.features.video.subtitle_file;

import std;

import imlui.features.video.decoder;
import imlui.features.video.subtitles;

export namespace imlui::video {

/// The subtitles in `file`; the message names it.
[[nodiscard]] std::expected<Subtitles, std::string> readSubtitles(const MediaSource& file);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// One more than there may be: Subtitles::parse() refuses that.
constexpr std::size_t mostRead = Subtitles::maxBytes + 1;

std::expected<std::string, std::string> readFile(const std::filesystem::path& path) {
    std::error_code ec;
    const auto kind = std::filesystem::status(path, ec).type();
    if (kind == std::filesystem::file_type::not_found) return std::unexpected{std::string{"no such file"}};
    if (kind == std::filesystem::file_type::directory) return std::unexpected{std::string{"it is a folder"}};
    std::ifstream in{path, std::ios::binary};
    if (!in) return std::unexpected{std::string{"the file can't be read"}};
    std::string text;
    constexpr std::size_t chunk = std::size_t{64} * 1024;
    while (in && text.size() < mostRead) {
        const std::size_t had = text.size();
        text.resize(had + chunk);
        in.read(text.data() + had, static_cast<std::streamsize>(chunk));
        text.resize(had + static_cast<std::size_t>(in.gcount()));
    }
    if (in.bad()) return std::unexpected{std::string{"the file can't be read"}};
    return text;
}

std::expected<std::string, std::string> readAddress([[maybe_unused]] const std::string& address) {
#if defined(__ANDROID__)
    if (address.starts_with("content://")) {
        const std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> in{SDL_IOFromFile(address.c_str(), "rb"),
                                                                       &SDL_CloseIO};
        if (!in) return std::unexpected{std::string{SDL_GetError()}};
        std::string text(mostRead, '\0');
        std::size_t had = 0;
        while (const std::size_t got = SDL_ReadIO(in.get(), text.data() + had, text.size() - had)) had += got;
        if (SDL_GetIOStatus(in.get()) == SDL_IO_STATUS_ERROR) return std::unexpected{std::string{SDL_GetError()}};
        text.resize(had);
        return text;
    }
#endif
    return std::unexpected{std::string{"a URL: only a resource or a file is read"}};
}

} // namespace

std::expected<Subtitles, std::string> readSubtitles(const MediaSource& file) {
    const auto parsed = [&]() -> std::expected<Subtitles, std::string> {
        if (file.kind == MediaSource::Kind::Memory)
            return Subtitles::parse({reinterpret_cast<const char*>(file.bytes.data()), file.bytes.size()});
        const auto text = file.kind == MediaSource::Kind::File ? readFile(file.path) : readAddress(file.name);
        if (!text) return std::unexpected{text.error()};
        return Subtitles::parse(*text);
    };
    return parsed().transform_error([&](const std::string& why) { return std::format("'{}': {}", file.name, why); });
}

} // namespace imlui::video
