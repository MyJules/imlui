// imlui_rc: the build-time tool behind imlui_add_resources (cmake/ImluiResources.cmake). It reads a resource manifest
// (imlui.tools.resource_manifest), encodes its files and writes them as a blob plus a C++ module that embeds the blob
// with `#embed`, and a dependency file for Ninja:
//
//     imlui_rc [--dev-paths] <manifest> <name> <output folder>
//         writes <output folder>/<name>.bin, <name>.cppm and <name>.d
//     imlui_rc --source-dirs <manifest> <name> <output folder>
//         writes <output folder>/<name>.cppm without the files (IMLUI_EMBED_RESOURCES=OFF): every package has only its
//         mount point and its group's base folder, and the module depends on nothing but the manifest
//     imlui_rc --packed <manifest> <name> <output folder>
//         writes <output folder>/<name>.cppm without the files or folders (IMLUI_PACK_RESOURCES=ON): every package
//         has only its mount point, the files being in <name>.pak next to the executable (imlui_pack writes it), and
//         `mount()` mounts that archive
//     imlui_rc --list <manifest> <listing file>
//         writes the manifest's file list (manifestListing()), only when it changed
//     imlui_rc --check-features [--strict] [--own <file>] <manifest> <names file> <stamp>
//         reads the manifest's Lua scripts for the names of features the program doesn't link (the names file, which
//         cmake/ImluiFeatures.cmake writes: a line `program <name>`, then `<lua name> <feature>` per name; less the
//         names of --own's file, the program's own, which it wrote with its Lua definitions: own_names.txt), prints a
//         warning for each name's first use in a script (imlui.tools.feature_scan), and writes <stamp> and its
//         dependency file <stamp>.d (the manifest, its files, its scanned folders). --strict: the uses are errors and
//         the run fails, writing no stamp
//     imlui_rc --translations <manifest>
//         for each translations/<language>.lua of the manifest, the texts its scripts give tr() that the file doesn't
//         translate, as lines to paste into it, then the ones it translates and no script uses. Run by hand or in CI:
//         it fails when one is missing
//     imlui_rc --png-ico <png> <ico>
//         writes a Windows icon holding the PNG as it is (pngIco()), only when it changed: imlui_add_app's ICON, the
//         same image the Android launcher icon is made from, becomes the executable's icon
//
// The dependency file lists the scanned folders, so adding or removing a file reruns imlui_rc, but on Windows Ninja
// reads folder times from the parent folder's listing, which NTFS updates lazily. So the build also runs
// `imlui_rc --list` on every build (cheap: no file is read) and makes the listing an input of the embedding.
//
// Encoding a file (zstd at level 19) is most of a run's time, so each file's encoded form is kept in
// <output folder>/<name>.cache/ (imlui.tools.encoding_cache): a rerun encodes only the files that changed, with the same
// result as encoding them all. The blob's size and hash are kept in <name>.bin.stamp, so an unchanged blob is
// recognized without reading the old one back.
//
// The generated module is `imlui.embedded.<name>`, exporting `imlui::embedded::<name>::packages()` (one
// ResourcePackage per group of the manifest: its files, its mount point and, with --dev-paths, the group's absolute
// base folder as the dev source folder, plus the group's selection (its `files`, `include` and `exclude`, and the
// manifest's path when it lies there, which no pattern matches), so the folder mount serves the same files) and
// `mount(Resources&)` (mounts every group's files). With --source-dirs the packages' files are null and
// `mount()` mounts the source folders instead.
export module imlui.tools.rc;

import std;

import imlui.tools.resource_encoding;
import imlui.tools.encoding_cache;
import imlui.tools.depfile;
import imlui.tools.feature_scan;
import imlui.tools.resource_manifest;
import imlui.tools.source_files;
import imlui.tools.translation_scan;
import imlui.language.own_texts;

export namespace imlui::tools {

/// The tool: `args` are the arguments after the program name, UTF-8 (toolMain()); returns the process exit code.
[[nodiscard]] int runRc(std::vector<std::string> args);

/// A Windows icon (.ico) holding `png` as its one image, unchanged: an icon entry may be a whole PNG file (Windows Vista
/// and later decode it), so no pixel is converted. The entry's size is the PNG's, from its IHDR chunk; 256 or more is
/// written as 0, which the format reads as 256 (a larger image is scaled down by Windows). nullopt, with the reason in
/// `error`, when `png` isn't a PNG.
[[nodiscard]] std::optional<std::vector<std::byte>> pngIco(std::span<const std::byte> png, std::string& error);

/// True when `name` can name a generated module and namespace: lowercase ASCII letters, digits and `_`, starting
/// with a letter.
[[nodiscard]] bool isResourceIdentifier(std::string_view name);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace fs = std::filesystem;

namespace {

/// `s` as a C++ string literal body. Octal escapes, so a following digit can't extend them.
std::string escaped(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\' || u < 0x20 || u >= 0x7f) {
            out += '\\';
            out += static_cast<char>('0' + ((u >> 6) & 7));
            out += static_cast<char>('0' + ((u >> 3) & 7));
            out += static_cast<char>('0' + (u & 7));
        } else {
            out += c;
        }
    }
    return out;
}

/// Leaves `file` alone (and its time: nothing that depends on it rebuilds) when it already holds `bytes`. Otherwise
/// replaces it whole (replaceFile), so an interrupted run never leaves a truncated blob or module whose time is newer
/// than its inputs. Ninja then rebuilds what includes it: clang lists a file pulled in with `#embed` in the
/// dependency file of the module that embeds it, like a header.
///
/// A file of another size has changed without reading it. With `stamped` (the blob, which may be large), the size, the
/// hash (contentHash) and the time of the bytes last written are kept in `<file>.stamp`: when the file still has that
/// size and time and the new bytes that hash, it holds them, without reading it back. Anything else (no stamp, a file
/// touched or edited since) compares the old contents.
bool writeIfChanged(const fs::path& file, std::span<const std::byte> bytes, bool stamped = false) {
    fs::path stampFile = file;
    stampFile += ".stamp";
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    const bool sameSize = !ec && size == bytes.size();
    const std::uint64_t hash = stamped ? contentHash(bytes) : 0;
    const auto stamp = [&] {
        std::error_code timeEc;
        const auto time = fs::last_write_time(file, timeEc);
        return timeEc ? std::string{}
                      : std::format("{} {:016x} {}\n", bytes.size(), hash, time.time_since_epoch().count());
    };
    if (sameSize) {
        if (stamped) {
            const auto kept = readFile(stampFile);
            const std::string current = stamp();
            if (kept && !current.empty() &&
                std::ranges::equal(*kept, std::as_bytes(std::span{current.data(), current.size()})))
                return true;
        }
        if (auto old = readFile(file); old && std::ranges::equal(*old, bytes)) {
            if (stamped) {
                const std::string current = stamp();
                (void)replaceFile(stampFile, std::as_bytes(std::span{current.data(), current.size()}));
            }
            return true;
        }
    }
    if (stamped) fs::remove(stampFile, ec); // stale from here on, until the new one is written
    if (!replaceFile(file, bytes)) return false;
    if (stamped) {
        const std::string current = stamp();
        (void)replaceFile(stampFile, std::as_bytes(std::span{current.data(), current.size()})); // only a shortcut
    }
    return true;
}

struct Record {
    std::string path;
    std::uint64_t offset = 0;
    std::uint64_t storedSize = 0;
    std::uint64_t size = 0;
    bool compressed = false;
};

/// One group as the generated module embeds it.
struct EmbeddedGroup {
    std::string mountPoint;
    std::string sourceDir; ///< "" without --dev-paths
    // The group's selection, for the folder mount (ResourceSelection); unused without a source folder.
    std::vector<std::string> files;
    std::vector<std::string> include;
    std::vector<std::string> exclude;
    std::vector<std::string> unmatched; ///< the manifest's path in sourceDir, when it lies there
    std::vector<Record> records;
};

/// The manifest's path inside folder `base` as a one-element list (no pattern matches the manifest, so the dev folder
/// mount serves it only when `files` lists it), or an empty list when it lies elsewhere.
std::vector<std::string> manifestIn(const fs::path& manifest, const fs::path& base) {
    std::error_code ec;
    const fs::path relative = fs::weakly_canonical(manifest, ec).lexically_relative(base);
    if (ec || relative.empty() || *relative.begin() == "..") return {};
    return {utf8(relative)};
}

/// `strings` as a C++ braced list of string literals.
std::string stringList(const std::vector<std::string>& strings) {
    std::string s = "{";
    for (std::size_t i = 0; i < strings.size(); ++i)
        s += (i ? ", \"" : "\"") + escaped(strings[i]) + "\"";
    return s + "}";
}

/// The group's ResourceSelection as a C++ expression; std::nullopt without a source folder (nothing to select from).
std::string selectionSource(const EmbeddedGroup& g) {
    if (g.sourceDir.empty()) return "std::nullopt";
    return "ResourceSelection{" + stringList(g.files) + ", " + stringList(g.include) + ", " + stringList(g.exclude) +
           ", " + stringList(g.unmatched) + "}";
}

/// `group` for the generated module, without records: mount point and, with `sourceDir`, the folder and selection.
EmbeddedGroup embeddedGroup(const ResourceManifest& manifest, const ResourceGroup& group, bool sourceDir) {
    EmbeddedGroup out;
    out.mountPoint = group.mountPoint;
    if (!sourceDir) return out;
    out.sourceDir = utf8(group.base);
    out.files = group.listed;
    out.include = group.include;
    out.exclude = group.exclude;
    out.unmatched = manifestIn(manifest.file, group.base);
    return out;
}

/// How the generated module's first line names the manifest: relative to the output folder (where the module is),
/// so the module doesn't depend on where the checkout and the build folder are (only --dev-paths and --source-dirs
/// write absolute folders, into the packages). Its file name when there's no relative path (another drive).
std::string manifestLabel(const fs::path& manifest, const fs::path& outDir) {
    std::error_code ec;
    const fs::path relative = fs::relative(manifest, outDir, ec);
    if (ec || relative.empty()) return utf8(manifest.filename());
    return utf8(relative);
}

/// The embedding module. `manifest` is how its header names the manifest (manifestLabel).
std::string moduleSource(std::string_view name, std::string_view manifest, const std::vector<EmbeddedGroup>& groups) {
    const std::string n{name};
    std::string s;
    s += "// Generated by imlui_rc (imlui_add_resources) from " + escaped(manifest) + ". Do not edit.\n";
    s += "export module imlui.embedded." + n + ";\n\n";
    s += "import std;\n\n";
    s += "import imlui.resources;\nimport imlui.resources.embedded_mount;\nimport imlui.resources.package;\n\n";
    s += "export namespace imlui::embedded::" + n + " {\n\n";
    s += "/// The manifest's groups, for defaultConfig(): each one's files, mount point and dev source folder.\n";
    for (const auto& g : groups) {
        s += "///  - `" + escaped(g.mountPoint) + "`: " + std::to_string(g.records.size()) + " files, ";
        s += g.sourceDir.empty() ? std::string{"no source folder (IMLUI_DEV_PATHS=OFF)"} : escaped(g.sourceDir);
        s += "\n";
    }
    s += "[[nodiscard]] std::vector<ResourcePackage> packages();\n";
    s += "/// Mounts the files of every package at its mount point.\n";
    s += "void mount(Resources& resources);\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n\nmodule :private;\n\n";
    s += "namespace imlui::embedded::" + n + " {\n\nnamespace {\n\n";
    s += "// #embed is a C23 feature that clang offers in C++ as an extension; this generated file is the one place\n";
    s += "// that uses it.\n";
    s += "#pragma clang diagnostic push\n#pragma clang diagnostic ignored \"-Wc23-extensions\"\n";
    // clang 24 calls the same warning -Wc++26-extensions (older versions know that name too: no unknown-warning).
    s += "#pragma clang diagnostic ignored \"-Wc++26-extensions\"\n";
    s += "constexpr unsigned char blob[] = {\n#embed \"" + n + ".bin\" if_empty(0)\n};\n";
    s += "#pragma clang diagnostic pop\n\n";
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const std::string index = std::to_string(i);
        const auto& records = groups[i].records;
        if (records.empty()) {
            s += "constexpr std::span<const EmbeddedMount::Record> records" + index + "{};\n\n";
        } else {
            s += "constexpr EmbeddedMount::Record records" + index + "[] = {\n";
            for (const auto& r : records)
                s += "    {\"" + escaped(r.path) + "\", " + std::to_string(r.offset) + ", " +
                     std::to_string(r.storedSize) + ", " + std::to_string(r.size) + ", " +
                     (r.compressed ? "true" : "false") + "},\n";
            s += "};\n\n";
        }
        // One group keeps the plain name in the mount's origin; several add the mount point.
        const std::string mountName = groups.size() == 1 ? n : n + " (" + groups[i].mountPoint + ")";
        s += "std::shared_ptr<EmbeddedMount> files" + index + "() {\n";
        s += "    static const auto instance = std::make_shared<EmbeddedMount>(\"" + escaped(mountName) +
             "\", std::as_bytes(std::span{blob}), records" + index + ");\n";
        s += "    return instance;\n}\n\n";
    }
    s += "} // namespace\n\n";
    s += "std::vector<ResourcePackage> packages() {\n    return {\n";
    for (std::size_t i = 0; i < groups.size(); ++i)
        s += "        {\"" + escaped(groups[i].mountPoint) + "\", files" + std::to_string(i) + "(), \"" +
             escaped(groups[i].sourceDir) + "\", " + selectionSource(groups[i]) + ", \"" + n + ".pak\"},\n";
    s += "    };\n}\n\n";
    s += "void mount(Resources& resources) {\n";
    s += "    for (const ResourcePackage& p : packages())\n        resources.mount(p.mountPoint, p.files);\n}\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n";
    return s;
}

/// The module for --source-dirs: the same API, packages without files.
std::string sourceDirsModuleSource(std::string_view name, std::string_view manifest,
                                   const std::vector<EmbeddedGroup>& groups) {
    const std::string n{name};
    std::string s;
    s += "// Generated by imlui_rc --source-dirs (imlui_add_resources, not embedded) from " + escaped(manifest) +
         ". Do not edit.\n";
    s += "export module imlui.embedded." + n + ";\n\n";
    s += "import std;\n\n";
    s += "import imlui.resources;\nimport imlui.resources.directory_mount;\nimport imlui.resources.package;\n\n";
    s += "export namespace imlui::embedded::" + n + " {\n\n";
    s += "/// The manifest's groups, for defaultConfig(). Not embedded (IMLUI_EMBED_RESOURCES=OFF): each one has its\n";
    s += "/// mount point and source folder, no files.\n";
    for (const auto& g : groups)
        s += "///  - `" + escaped(g.mountPoint) + "`: " + escaped(g.sourceDir) + "\n";
    s += "[[nodiscard]] std::vector<ResourcePackage> packages();\n";
    s += "/// Mounts the source folder of every package at its mount point.\n";
    s += "void mount(Resources& resources);\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n\nmodule :private;\n\n";
    s += "namespace imlui::embedded::" + n + " {\n\n";
    s += "std::vector<ResourcePackage> packages() {\n    return {\n";
    for (const auto& g : groups)
        s += "        {\"" + escaped(g.mountPoint) + "\", nullptr, \"" + escaped(g.sourceDir) + "\", " +
             selectionSource(g) + ", \"" + n + ".pak\"},\n";
    s += "    };\n}\n\n";
    s += "void mount(Resources& resources) {\n";
    s += "    for (const ResourcePackage& p : packages()) {\n";
    s += "        const std::u8string dir{p.sourceDir.begin(), p.sourceDir.end()};\n";
    s += "        resources.mount(p.mountPoint, std::make_shared<DirectoryMount>(std::filesystem::path{dir}, "
         "p.selection));\n";
    s += "    }\n}\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n";
    return s;
}

/// The module for --packed: the same API, packages without files or source folders. The files are in the archive
/// `<name>.pak` that imlui_add_resources writes next to the executables (IMLUI_PACK_RESOURCES=ON), and that
/// imlui_add_app puts into an Android app's assets; defaultConfig() mounts it with every other archive there, and
/// `mount()` mounts it alone.
std::string packedModuleSource(std::string_view name, std::string_view manifest,
                               const std::vector<EmbeddedGroup>& groups) {
    const std::string n{name};
    std::string s;
    s += "// Generated by imlui_rc --packed (imlui_add_resources, IMLUI_PACK_RESOURCES=ON) from " + escaped(manifest) +
         ". Do not edit.\n";
    s += "export module imlui.embedded." + n + ";\n\n";
    s += "import std;\n\n";
    s += "import imlui.log;\nimport imlui.platform.app_assets;\nimport imlui.platform.process;\n"
         "import imlui.resources;\nimport imlui.resources.package;\nimport imlui.resources.pak_mount;\n\n";
    s += "export namespace imlui::embedded::" + n + " {\n\n";
    s += "/// The manifest's groups, for defaultConfig(). Packed (IMLUI_PACK_RESOURCES=ON): each one has only its mount\n";
    s += "/// point; the files are in `" + n + ".pak` next to the executable (on Android in the APK's assets).\n";
    for (const auto& g : groups)
        s += "///  - `" + escaped(g.mountPoint) + "`\n";
    s += "[[nodiscard]] std::vector<ResourcePackage> packages();\n";
    s += "/// Mounts `" + n + ".pak`, next to the executable (on Android in the APK's assets), at the mount\n"
         "/// point stored in it.\n";
    s += "void mount(Resources& resources);\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n\nmodule :private;\n\n";
    s += "namespace imlui::embedded::" + n + " {\n\n";
    s += "std::vector<ResourcePackage> packages() {\n    return {\n";
    for (const auto& g : groups)
        s += "        {\"" + escaped(g.mountPoint) + "\", nullptr, \"\", std::nullopt, \"" + n + ".pak\"},\n";
    s += "    };\n}\n\n";
    s += "void mount(Resources& resources) {\n";
    s += "    std::string error;\n";
    s += "    std::shared_ptr<PakMount> pak;\n";
    s += "    if constexpr (platform::hasAppAssets) {\n";
    s += "        pak = PakMount::openAppAsset(\"" + n + ".pak\", &error);\n";
    s += "    } else if (const std::optional<std::filesystem::path> exe = platform::executablePath()) {\n";
    s += "        pak = PakMount::open(exe->parent_path() / \"" + n + ".pak\", &error);\n";
    s += "    } else {\n";
    s += "        error = \"the executable's folder is unknown\";\n";
    s += "    }\n";
    s += "    if (!pak) {\n        log::error(\"can't mount " + n + ".pak: {}\", error);\n        return;\n    }\n";
    s += "    const std::string at = pak->mountPoint();\n";
    s += "    resources.mount(at, std::move(pak));\n}\n\n";
    s += "} // namespace imlui::embedded::" + n + "\n";
    return s;
}

int fail(std::string_view message) {
    std::cerr << "imlui_rc: " << message << '\n';
    return 1;
}

} // namespace

bool isResourceIdentifier(std::string_view name) {
    if (name.empty() || name.front() < 'a' || name.front() > 'z') return false;
    for (const char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

std::optional<std::vector<std::byte>> pngIco(std::span<const std::byte> png, std::string& error) {
    // The signature, then the IHDR chunk first (length 13, type, width, height: big-endian).
    constexpr std::array<std::uint8_t, 8> signature{0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    const auto byte = [&](std::size_t i) { return std::to_integer<std::uint32_t>(png[i]); };
    const auto big32 = [&](std::size_t i) { return byte(i) << 24 | byte(i + 1) << 16 | byte(i + 2) << 8 | byte(i + 3); };
    if (png.size() < 33 || !std::ranges::equal(png.first(8), signature, {}, [](std::byte b) {
            return std::to_integer<std::uint8_t>(b);
        })) {
        error = "not a PNG file";
        return std::nullopt;
    }
    if (big32(8) != 13 || !std::ranges::equal(png.subspan(12, 4), std::string_view{"IHDR"}, {},
                                              [](std::byte b) { return std::to_integer<char>(b); })) {
        error = "a PNG without an IHDR chunk first";
        return std::nullopt;
    }
    const std::uint32_t width = big32(16);
    const std::uint32_t height = big32(20);
    if (width == 0 || height == 0) {
        error = "a PNG of no size";
        return std::nullopt;
    }
    if (png.size() > std::numeric_limits<std::uint32_t>::max() - 22) {
        error = "a PNG too large for an icon";
        return std::nullopt;
    }
    // ICONDIR (reserved, type 1 = icon, one image), one ICONDIRENTRY (width, height, colors, reserved, planes, bits
    // per pixel, size, offset), then the image: little-endian.
    std::vector<std::byte> ico;
    ico.reserve(22 + png.size());
    const auto put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            ico.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xffu));
    };
    put(0, 2);
    put(1, 2);
    put(1, 2);
    put(width >= 256 ? 0 : width, 1);
    put(height >= 256 ? 0 : height, 1);
    put(0, 1);
    put(0, 1);
    put(1, 2);
    put(32, 2);
    put(static_cast<std::uint32_t>(png.size()), 4);
    put(22, 4);
    ico.insert(ico.end(), png.begin(), png.end());
    return ico;
}

/// imlui_rc --check-features (above).
int checkFeatures(std::vector<std::string> args) {
    const bool strict = !args.empty() && args.front() == "--strict";
    if (strict) args.erase(args.begin());
    std::set<std::string, std::less<>> own;
    if (args.size() >= 2 && args.front() == "--own") {
        const auto ownText = readFile(pathFromUtf8(args[1]));
        if (!ownText) return fail("can't read '" + args[1] + "'");
        std::istringstream in{std::string{reinterpret_cast<const char*>(ownText->data()), ownText->size()}};
        for (std::string name; in >> name;)
            own.insert(std::move(name));
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.size() != 3)
        return fail("usage: imlui_rc --check-features [--strict] [--own <file>] <manifest> <names file> <stamp>");
    std::string error;
    const auto manifest = loadManifest(pathFromUtf8(args[0]), error);
    if (!manifest) return fail(error);
    const auto namesText = readFile(pathFromUtf8(args[1]));
    if (!namesText) return fail("can't read '" + args[1] + "'");
    std::string program = "the program";
    std::map<std::string, std::string, std::less<>> featureOf;
    std::set<std::string, std::less<>> names;
    {
        std::istringstream in{std::string{reinterpret_cast<const char*>(namesText->data()), namesText->size()}};
        std::string first;
        std::string second;
        while (in >> first >> second) {
            if (first == "program") {
                program = second;
            } else if (!own.contains(first)) {
                names.insert(first);
                featureOf.insert_or_assign(first, second);
            }
        }
    }
    int count = 0;
    for (const auto& group : manifest->groups) {
        if (names.empty()) break;
        for (const auto& f : group.files) {
            if (!f.path.ends_with(".lua")) continue;
            const auto data = readFile(f.file);
            if (!data) return fail("can't read '" + utf8(f.file) + "'");
            const std::string_view source{reinterpret_cast<const char*>(data->data()), data->size()};
            std::string shown = utf8(f.file);
            std::ranges::replace(shown, '\\', '/');
            for (const FeatureNameUse& use : featureNameUses(source, names)) {
                const std::string& feature = featureOf.find(use.name)->second;
                std::string more;
                if (use.laterUses > 0)
                    more = std::format(" ({} more use{} in this file)", use.laterUses, use.laterUses == 1 ? "" : "s");
                std::cout << std::format("{}:{}: {}: {} is the {} feature's, which {} doesn't link: add {} to its "
                                         "FEATURES (imlui_add_app({} ... FEATURES {})){}\n",
                                         shown, use.line, strict ? "error" : "warning", use.name,
                                         feature, program, feature, program, feature, more);
                ++count;
            }
        }
    }
    std::cout.flush();
    if (strict && count > 0) return 1;
    const fs::path stamp = pathFromUtf8(args[2]);
    const std::string text = std::format("{} use(s) of features {} doesn't link\n", count, program);
    if (!replaceFile(stamp, std::as_bytes(std::span{text}), &error))
        return fail("can't write '" + args[2] + "': " + error);
    fs::path depfile = stamp;
    depfile += ".d";
    if (!writeDepfile(depfile, stamp, manifestDependencies(*manifest)))
        return fail("can't write '" + utf8(depfile) + "'");
    return 0;
}

/// imlui_rc --translations (above).
int checkTranslations(const std::string& manifestFile) {
    std::string error;
    const auto manifest = loadManifest(pathFromUtf8(manifestFile), error);
    if (!manifest) return fail(error);
    std::map<std::string, std::string> used; // each text, and where it is used first
    std::map<std::string, std::set<std::string, std::less<>>> files;
    for (const auto& group : manifest->groups) {
        for (const auto& f : group.files) {
            if (!f.path.ends_with(".lua")) continue;
            const auto data = readFile(f.file);
            if (!data) return fail("can't read '" + utf8(f.file) + "'");
            const std::string_view source{reinterpret_cast<const char*>(data->data()), data->size()};
            if (f.path.starts_with("translations/") || f.path.contains("/translations/")) {
                files.emplace(f.path, translatedTexts(source));
                continue;
            }
            for (const TranslationUse& use : translationUses(source)) {
                const std::string where = std::format("{}:{}", f.path, use.line);
                if (use.text.empty())
                    std::cout << where << ": tr() of something else than a text written here isn't checked\n";
                else
                    used.emplace(use.text, where);
            }
        }
    }
    if (files.empty()) return fail("no translations/<language>.lua in '" + manifestFile + "'");
    const auto quoted = [](std::string_view text) {
        std::string out = "\"";
        for (const char c : text) {
            if (c == '"' || c == '\\') out += '\\';
            if (c == '\n')
                out += "\\n";
            else
                out += c;
        }
        return out + '"';
    };
    const std::vector<std::string_view> own = language::ownTexts();
    bool complete = true;
    for (const auto& [path, texts] : files) {
        std::string missing;
        std::string unused;
        std::size_t missingCount = 0;
        for (const auto& [text, where] : used) {
            if (texts.contains(text)) continue;
            ++missingCount;
            missing += std::format("    [{}] = \"\", -- {}\n", quoted(text), where);
        }
        for (const std::string& text : texts)
            if (!used.contains(text) && std::ranges::find(own, text) == own.end())
                unused += std::format("    {}\n", quoted(text));
        if (path.ends_with("/en.lua") || path == "translations/en.lua") missing.clear(); // the scripts are in English
        std::cout << std::format("{}: {}\n", path,
                                 missing.empty() ? "complete"
                                                 : std::format("{} of {} texts not translated:", missingCount, used.size()))
                  << missing;
        if (!unused.empty()) std::cout << "  no script uses:\n" << unused;
        if (!missing.empty()) complete = false;
    }
    std::cout.flush();
    return complete ? 0 : 1;
}

int runRc(std::vector<std::string> args) {
    if (!args.empty() && args[0] == "--check-features") {
        args.erase(args.begin());
        return checkFeatures(std::move(args));
    }
    if (args.size() == 2 && args[0] == "--translations") return checkTranslations(args[1]);
    if (args.size() == 3 && args[0] == "--png-ico") {
        const auto png = readFile(pathFromUtf8(args[1]));
        if (!png) return fail("can't read '" + args[1] + "'");
        std::string error;
        const auto ico = pngIco(*png, error);
        if (!ico) return fail("'" + args[1] + "': " + error);
        if (!writeIfChanged(pathFromUtf8(args[2]), *ico)) return fail("can't write '" + args[2] + "'");
        return 0;
    }
    if (args.size() == 3 && args[0] == "--list") {
        std::string error;
        const auto manifest = loadManifest(pathFromUtf8(args[1]), error);
        if (!manifest) return fail(error);
        const std::string listing = manifestListing(*manifest);
        if (!writeIfChanged(pathFromUtf8(args[2]), std::as_bytes(std::span{listing})))
            return fail("can't write '" + std::string{args[2]} + "'");
        return 0;
    }
    const bool devPaths = !args.empty() && args.front() == "--dev-paths";
    const bool sourceDirs = !args.empty() && args.front() == "--source-dirs";
    const bool packed = !args.empty() && args.front() == "--packed";
    if (devPaths || sourceDirs || packed) args.erase(args.begin());
    if (args.size() != 3)
        return fail("usage: imlui_rc [--dev-paths | --source-dirs | --packed] <manifest> <name> <output folder>\n"
                    "       imlui_rc --list <manifest> <listing file>\n"
                    "       imlui_rc --check-features [--strict] [--own <file>] <manifest> <names file> <stamp>\n"
                    "       imlui_rc --translations <manifest>\n"
                    "       imlui_rc --png-ico <png> <ico>");
    const std::string name{args[1]};
    if (!isResourceIdentifier(name)) return fail("invalid name '" + name + "'");
    std::string error;
    const auto manifest = loadManifest(pathFromUtf8(args[0]), error);
    if (!manifest) return fail(error);

    const fs::path outDir = pathFromUtf8(args[2]);
    std::error_code ec;
    fs::create_directories(outDir, ec);
    const fs::path moduleFile = fs::absolute(outDir / (name + ".cppm"), ec);
    if (sourceDirs || packed) {
        std::vector<EmbeddedGroup> groups;
        for (const auto& group : manifest->groups)
            groups.push_back(embeddedGroup(*manifest, group, sourceDirs));
        const std::string label = manifestLabel(manifest->file, outDir);
        const std::string source =
            packed ? packedModuleSource(name, label, groups) : sourceDirsModuleSource(name, label, groups);
        if (!writeIfChanged(moduleFile, std::as_bytes(std::span{source})))
            return fail("can't write to '" + utf8(outDir) + "'");
        return 0;
    }

    std::vector<std::byte> blob;
    std::vector<EmbeddedGroup> groups;
    EncodingCache cache{outDir / (name + ".cache")};
    for (const auto& group : manifest->groups) {
        auto& out = groups.emplace_back(embeddedGroup(*manifest, group, devPaths));
        for (const auto& f : group.files) {
            const auto data = readFile(f.file);
            if (!data) return fail("can't read '" + utf8(f.file) + "'");
            const EncodedResource encoded = cache.encode(f.path, *data, f.compress);
            out.records.push_back({f.path, blob.size(), encoded.stored.size(), encoded.size, encoded.compressed});
            blob.insert(blob.end(), encoded.stored.begin(), encoded.stored.end());
        }
    }

    cache.prune();

    const std::string source = moduleSource(name, manifestLabel(manifest->file, outDir), groups);
    if (!writeIfChanged(outDir / (name + ".bin"), blob, true) ||
        !writeIfChanged(moduleFile, std::as_bytes(std::span{source})) ||
        !writeDepfile(outDir / (name + ".d"), moduleFile, manifestDependencies(*manifest)))
        return fail("can't write to '" + utf8(outDir) + "'");
    return 0;
}

} // namespace imlui::tools
