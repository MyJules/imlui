// PakMount: a .pak archive (see imlui.resources.pak_format) as a resource mount, e.g. `data.pak` next to the
// executable, or among an Android app's assets. A file is read into memory once, when it's opened; an asset is used
// where the asset manager has it (mapped from the APK when stored uncompressed). Stored files are served from those
// bytes, compressed ones are decompressed when read (see PackedMount).
export module imlui.resources.pak_mount;

import std;

import imlui.platform.app_assets;
import imlui.resources.packed_mount;
import imlui.resources.pak_format;

export namespace imlui {

/// The files of one .pak archive, held in memory. The archive names its own mount point (mountPoint()).
class PakMount final : public PackedMount {
public:
    /// Reads and checks the archive at `file`. nullptr, with the reason in `error` when given, when it can't be
    /// read or isn't a valid archive. Its header is checked before the file is read whole, so a large file that
    /// isn't an archive costs nothing, and one larger than pakMaxArchiveSize or too large to allocate fails cleanly.
    /// Never throws.
    [[nodiscard]] static std::shared_ptr<PakMount> open(const std::filesystem::path& file,
                                                        std::string* error = nullptr);
    /// The mount point the archive at `file` names (mountPoint()), from its header alone: the rest isn't read. nullopt,
    /// with the reason in `error` when given, when the header isn't valid (as open() would fail). Never throws.
    [[nodiscard]] static std::optional<std::string> readMountPoint(const std::filesystem::path& file,
                                                                   std::string* error = nullptr);
    /// The archive in `bytes`; `name` is for origin(). Never throws.
    [[nodiscard]] static std::shared_ptr<PakMount> fromBytes(std::vector<std::byte> bytes, std::string name,
                                                             std::string* error = nullptr);
    /// The archive in `bytes`, memory that `owner` keeps alive (the mount holds it); `name` is for origin(). No copy.
    /// Never throws.
    [[nodiscard]] static std::shared_ptr<PakMount> fromMemory(std::span<const std::byte> bytes,
                                                              std::shared_ptr<const void> owner, std::string name,
                                                              std::string* error = nullptr);
    /// The archive `name` among the app's assets (platform::openAppAsset(): on Android the APK's assets/), used in
    /// place. nullptr, with the reason in `error` when given, where there are no app assets, when there is no such
    /// asset or it isn't a valid archive. Never throws.
    [[nodiscard]] static std::shared_ptr<PakMount> openAppAsset(std::string_view name, std::string* error = nullptr);

    /// The full folder name the archive asks to be mounted at (`app:/`, `imlui:/fonts/`).
    [[nodiscard]] const std::string& mountPoint() const;
    [[nodiscard]] std::string origin() const override;

private:
    PakMount(std::shared_ptr<const void> owner, std::vector<Entry> entries, std::string mountPoint, std::string name);

    std::shared_ptr<const void> m_owner; ///< keeps the whole archive alive; the entries point into it
    std::string m_mountPoint;
    std::string m_name;
};

} // namespace imlui

module :private;

namespace imlui {

namespace fs = std::filesystem;

PakMount::PakMount(std::shared_ptr<const void> owner, std::vector<Entry> entries, std::string mountPoint,
                   std::string name)
    : PackedMount{std::move(entries)}, m_owner{std::move(owner)}, m_mountPoint{std::move(mountPoint)},
      m_name{std::move(name)} {}

std::shared_ptr<PakMount> PakMount::fromBytes(std::vector<std::byte> bytes, std::string name, std::string* error) {
    try {
        // The vector's heap buffer stays where it is when the vector moves into the owner.
        const std::span<const std::byte> archive{bytes};
        auto owner = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
        return fromMemory(archive, std::move(owner), std::move(name), error);
    } catch (const std::exception& e) { // out of memory for the owner
        if (error) *error = e.what();
        return nullptr;
    }
}

std::shared_ptr<PakMount> PakMount::fromMemory(std::span<const std::byte> archive, std::shared_ptr<const void> owner,
                                               std::string name, std::string* error) {
    try {
        auto index = parsePak(archive, error);
        if (!index) return nullptr;
        std::vector<Entry> entries;
        entries.reserve(index->entries.size());
        for (auto& e : index->entries)
            entries.push_back(
                {std::move(e.path),
                 archive.subspan(static_cast<std::size_t>(e.offset), static_cast<std::size_t>(e.storedSize)), e.size,
                 e.compressed});
        return std::shared_ptr<PakMount>{
            new PakMount{std::move(owner), std::move(entries), std::move(index->mountPoint), std::move(name)}};
    } catch (const std::exception& e) { // out of memory for the index of a huge archive
        if (error) *error = e.what();
        return nullptr;
    }
}

std::shared_ptr<PakMount> PakMount::open(const fs::path& file, std::string* error) {
    std::string name;
    const auto failed = [&](std::string_view reason) -> std::shared_ptr<PakMount> {
        if (error) *error = "'" + name + "': " + std::string{reason};
        return nullptr;
    };
    try {
        const std::u8string u8 = file.generic_u8string();
        name.assign(u8.begin(), u8.end());
        std::error_code ec;
        const std::uintmax_t size = fs::file_size(file, ec);
        std::ifstream in{file, std::ios::binary};
        if (ec || !in) return failed("can't read it");
        // The magic first: whatever else lies next to the executable under a .pak name isn't read whole.
        std::array<char, pakMagic.size()> magic{};
        if (!in.read(magic.data(), static_cast<std::streamsize>(magic.size())) ||
            std::string_view{magic.data(), magic.size()} != pakMagic)
            return failed("not a .pak archive (bad magic)");
        if (size > pakMaxArchiveSize || size > std::numeric_limits<std::size_t>::max())
            return failed("too large for a .pak archive (" + std::to_string(size) + " bytes)");
        std::vector<std::byte> bytes;
        try {
            bytes.resize(static_cast<std::size_t>(size));
        } catch (const std::bad_alloc&) {
            return failed("out of memory reading " + std::to_string(size) + " bytes");
        }
        in.seekg(0);
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
        bytes.resize(static_cast<std::size_t>(in.gcount()));
        std::string reason;
        auto pak = fromBytes(std::move(bytes), name, &reason);
        if (!pak) return failed(reason);
        return pak;
    } catch (const std::exception& e) {
        return failed(e.what());
    }
}

std::shared_ptr<PakMount> PakMount::openAppAsset(std::string_view name, std::string* error) {
    try {
        std::optional<platform::AppAsset> asset = platform::openAppAsset(name, error);
        if (!asset) return nullptr;
        const std::string label = "assets/" + std::string{name};
        std::string reason;
        auto pak = fromMemory(asset->bytes, std::move(asset->owner), label, &reason);
        if (!pak && error) *error = "'" + label + "': " + reason;
        return pak;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return nullptr;
    }
}

std::optional<std::string> PakMount::readMountPoint(const fs::path& file, std::string* error) {
    std::string name;
    const auto failed = [&](std::string_view reason) -> std::optional<std::string> {
        if (error) *error = "'" + name + "': " + std::string{reason};
        return std::nullopt;
    };
    try {
        const std::u8string u8 = file.generic_u8string();
        name.assign(u8.begin(), u8.end());
        std::ifstream in{file, std::ios::binary};
        if (!in) return failed("can't read it");
        // The fixed part, then as much of the mount point as its length says (less when the file ends first: the
        // parse reports a truncated header).
        std::vector<std::byte> head(pakHeaderFixedSize);
        in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<std::size_t>(in.gcount()));
        if (head.size() == pakHeaderFixedSize) {
            std::size_t length = 0;
            for (std::size_t i = 0; i < 4; ++i)
                length |= std::to_integer<std::size_t>(head[pakHeaderFixedSize - 4 + i]) << (8 * i);
            std::error_code ec;
            const std::uintmax_t size = fs::file_size(file, ec);
            if (ec) return failed("can't read it");
            // The file may have shrunk since the read (below the header even): nothing more to read then.
            const std::uintmax_t rest = size > pakHeaderFixedSize ? size - pakHeaderFixedSize : 0;
            length = static_cast<std::size_t>(std::min<std::uintmax_t>(length, rest));
            head.resize(pakHeaderFixedSize + length);
            in.read(reinterpret_cast<char*>(head.data() + pakHeaderFixedSize), static_cast<std::streamsize>(length));
            head.resize(pakHeaderFixedSize + static_cast<std::size_t>(in.gcount()));
        }
        std::string reason;
        auto point = parsePakMountPoint(head, &reason);
        if (!point) return failed(reason);
        return point;
    } catch (const std::exception& e) {
        return failed(e.what());
    }
}

const std::string& PakMount::mountPoint() const { return m_mountPoint; }

std::string PakMount::origin() const { return "pak '" + m_name + "'"; }

} // namespace imlui
