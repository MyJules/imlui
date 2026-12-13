// The definitions of imlui.app.config, except defaultConfig() (default_config.cpp). An implementation unit rather
// than the interface's private module fragment: a module with a private fragment can have no other unit
// ([module.private.frag]), and default_config.cpp is one, compiled into another target (see defaultConfigWith()).
// Module-only translation unit (headers only in the global module fragment).
module;

#if defined(_WIN32)
#include <stdlib.h> // _wgetenv: the environment in UTF-16, not in `import std`
#endif

module imlui.app.config;

import std;

import imlui.features.linked;
import imlui.log;
import imlui.platform.app_assets;
import imlui.platform.graphics_api;
import imlui.platform.process;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.package;
import imlui.resources.pak_mount;
import imlui.resources.path_text;
import imlui.skin.linked;
import imlui.theme.linked_icons;

namespace imlui {

namespace fs = std::filesystem;

namespace {

/// `arg` relative to the current folder, or to `exeDir` when it only exists there.
fs::path resolveScript(const fs::path& arg, const fs::path& exeDir) {
    std::error_code ec;
    if (arg.is_relative() && !fs::exists(arg, ec) && fs::exists(exeDir / arg, ec)) return exeDir / arg;
    return fs::absolute(arg, ec);
}

/// The value of environment variable `name`, "" when unset.
std::string environment(const char* name) {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s. It's read once at startup and nothing else changes the
    // environment, so the plain call is fine and stays portable.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* value = std::getenv(name);
#pragma clang diagnostic pop
    return value ? std::string{value} : std::string{};
}

/// The value of environment variable `name` (ASCII) as a path, empty when unset. On Windows from the UTF-16
/// environment: getenv's copy is in the ANSI code page, not UTF-8, and loses what that can't spell. Elsewhere the
/// bytes as they are, the file system's own encoding.
fs::path environmentPath(std::string_view name) {
#if defined(_WIN32)
    const std::wstring wideName{name.begin(), name.end()};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // like getenv in environment()
    const wchar_t* value = _wgetenv(wideName.c_str());
#pragma clang diagnostic pop
    return value ? fs::path{value} : fs::path{};
#else
    return fs::path{environment(std::string{name}.c_str())};
#endif
}

bool isDirectory(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

fs::path pathFromUtf8(std::string_view s) { return fs::path{std::u8string{s.begin(), s.end()}}; }

/// Takes `<name> <value>` / `<name>=<value>` out of `args` (after args[0]) and returns its value ("" without it; the
/// last one when given twice).
fs::path takeOption(std::vector<fs::path>& args, std::string_view name) {
    // Compared in the OS's encoding: an argument with no UTF-8 form (an unpaired surrogate on Windows) isn't it, and
    // converting it would throw.
    const fs::path::string_type option = fs::path{name}.native();
    fs::path dir;
    for (std::size_t i = 1; i < args.size();) {
        const fs::path::string_type& arg = args[i].native();
        if (arg == option && i + 1 < args.size()) {
            dir = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 2));
        } else if (arg.size() > option.size() && arg.starts_with(option) && arg[option.size()] == '=') {
            dir = fs::path{arg.substr(option.size() + 1)};
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    return dir;
}

/// Whether `file`'s extension is `ext` (".pak", lowercase), in any case (`DATA.PAK` on Windows, where names don't
/// differ by case).
bool hasExtension(const fs::path& file, std::string_view ext) {
    // In the OS's encoding, like takeOption(): any file may lie next to the executable.
    using Char = fs::path::value_type;
    const fs::path fileExt = file.extension();
    const auto lower = [](Char c) {
        return c >= Char{'A'} && c <= Char{'Z'} ? static_cast<Char>(c - Char{'A'} + Char{'a'}) : c;
    };
    return std::ranges::equal(fileExt.native(), ext, {}, lower, [](char c) { return static_cast<Char>(c); });
}

bool isPakName(const fs::path& file) { return hasExtension(file, ".pak"); }

/// A program argument for scripts: in UTF-8 as given (`\` kept), or pathToUtf8Lossy()'s form when it has no UTF-8 one.
std::string argumentText(const fs::path& arg) {
    try {
        const std::u8string s = arg.u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::system_error&) {
        return pathToUtf8Lossy(arg);
    }
}

/// The prefix of mount point `point` (`app` for `app:/x/`).
std::string_view prefixOf(std::string_view point) { return point.substr(0, point.find(':')); }

/// `s` with ASCII letters in lowercase: archive names compare so (`IMLUI.PAK` on Windows, where names don't differ by
/// case; the names imlui_add_resources gives are lowercase).
std::string lowerAscii(std::string_view s) {
    std::string out{s};
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

/// False for an add-on skin's archive (`imlui_skin_*.pak`) that no linked skin's package names, for an icon pack's
/// (`imlui_icons_*.pak`) that no linked pack's names, and for a feature's (`imlui_feature_*.pak`) that no linked
/// feature's names: the program was built without that add-on, and another program's build put its archive there.
bool wantedArchive(std::string_view fileName) {
    const std::string name = lowerAscii(fileName);
    const auto names = [&](const ResourcePackage& p) { return lowerAscii(p.archive) == name; };
    if (name.starts_with("imlui_skin_")) return std::ranges::any_of(linkedSkinPackages(), names);
    if (name.starts_with("imlui_icons_")) return std::ranges::any_of(linkedIconPackPackages(), names);
    if (name.starts_with("imlui_feature_")) return std::ranges::any_of(linkedFeaturePackages(), names);
    return true;
}

/// Mounts `pak` (nullptr: failed, `error` says why: logged) at its mount point. True when it was mounted.
bool mountPak(Resources& resources, std::shared_ptr<PakMount> pak, const std::string& error, std::string_view name,
              std::vector<std::string>* mountPoints, std::vector<std::string>* archives) {
    if (!pak) {
        log::warn("skipping {}", error);
        return false;
    }
    const std::string at = pak->mountPoint(); // before the move below: argument order is unspecified
    if (!resources.mount(at, std::move(pak))) return false;
    if (mountPoints) mountPoints->push_back(at);
    if (archives) archives->emplace_back(name);
    return true;
}

} // namespace

int mountPaks(Resources& resources, const fs::path& folder, std::string_view skipPrefix,
              std::vector<std::string>* mountPoints, std::vector<std::string>* archives) {
    std::vector<fs::path> paks;
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code entryEc; // one entry that can't be queried mustn't end the listing
        if (isPakName(it->path()) && it->is_regular_file(entryEc)) paks.push_back(it->path());
    }
    std::ranges::sort(paks);
    int mounted = 0;
    for (const auto& file : paks) {
        const std::string name = pathToUtf8Lossy(file.filename());
        if (!wantedArchive(name)) continue;
        std::string error;
        // The header first: an archive whose prefix is skipped (a script on the command line replaces app:/) isn't
        // read whole. Neither call throws: a junk or huge file is an error like any other.
        const auto point = PakMount::readMountPoint(file, &error);
        if (point && !skipPrefix.empty() && prefixOf(*point) == skipPrefix) continue;
        if (mountPak(resources, point ? PakMount::open(file, &error) : nullptr, error, name, mountPoints, archives))
            ++mounted;
    }
    return mounted;
}

int mountAssetPaks(Resources& resources, std::string_view skipPrefix, std::vector<std::string>* mountPoints,
                   std::vector<std::string>* archives) {
    std::vector<std::string> paks = platform::listAppAssets(""); // none without app assets
    std::erase_if(paks, [](const std::string& name) { return !isPakName(pathFromUtf8(name)); });
    std::ranges::sort(paks);
    int mounted = 0;
    for (const std::string& name : paks) {
        if (!wantedArchive(name)) continue;
        std::string error;
        // Used in place (mapped from the APK when stored), so the header is no cheaper to read alone.
        auto pak = PakMount::openAppAsset(name, &error);
        if (pak && !skipPrefix.empty() && prefixOf(pak->mountPoint()) == skipPrefix) continue;
        if (mountPak(resources, std::move(pak), error, name, mountPoints, archives)) ++mounted;
    }
    return mounted;
}

EngineConfig defaultConfigWith(int argc, char** argv, std::vector<ResourcePackage> library,
                               std::vector<ResourcePackage> app) {
    // The executable's folder from the OS when argv is the process's own (a bare name found through PATH or a path
    // relative to another folder would point elsewhere), else from argv[0] (a host or a test passing its own list).
    platform::ProcessArguments args = platform::processArguments(argc, argv);
    // `--` ends imlui's arguments: what follows is the script's (EngineConfig::scriptArguments), never an option of
    // imlui's nor the script.
    std::vector<fs::path> passed;
    if (const auto end =
            std::ranges::find(args.args.begin() + (args.args.empty() ? 0 : 1), args.args.end(), fs::path{"--"});
        end != args.args.end()) {
        passed.assign(end + 1, args.args.end());
        args.args.erase(end, args.args.end());
    }
    // imlui's options first, so that they're never taken for the script.
    fs::path luaDefinitions = takeOption(args.args, "--lua-defs");
    if (luaDefinitions.empty()) luaDefinitions = environmentPath("IMLUI_LUA_DEFS");
    const fs::path backend = takeOption(args.args, "--backend");
    fs::path screenshot = takeOption(args.args, "--screenshot");
    const fs::path screenshotAfter = takeOption(args.args, "--screenshot-after");
    fs::path exe = args.args.empty() ? fs::path{} : args.args[0];
    if (args.ofThisProcess)
        if (auto real = platform::executablePath()) exe = std::move(*real);
    std::error_code ec;
    const fs::path exeDir = fs::absolute(exe, ec).parent_path();
    // The script is the first argument that isn't an option and names a `.lua` file: one starting with `-` is the
    // host's, the app's or the OS's (macOS passes `-psn_...` to an app started from the Finder), never a script
    // (`./-x.lua` names one that starts so); any other is the app's (`my_app notes.txt`, `--page lists`).
    const auto scriptIt =
        std::ranges::find_if(args.args.begin() + (args.args.empty() ? 0 : 1), args.args.end(),
                             [](const fs::path& a) { return !a.native().starts_with('-') && hasExtension(a, ".lua"); });
    const bool scriptArg = scriptIt != args.args.end();
    // The script's arguments: every other one after argv[0], then those after `--`, in UTF-8 (an unpaired surrogate
    // replaced: Lua strings are bytes, but the scripts' text is UTF-8).
    std::vector<std::string> scriptArguments;
    for (auto it = args.args.begin() + (args.args.empty() ? 0 : 1); it != args.args.end(); ++it)
        if (it != scriptIt) scriptArguments.push_back(argumentText(*it));
    for (const fs::path& a : passed)
        scriptArguments.push_back(argumentText(a));
    // A script on the command line is the app: nothing else is mounted at app:/.
    const std::string_view replaced = scriptArg ? "app" : "";

    std::vector<ResourcePackage> packages = std::move(library);
    for (ResourcePackage& p : app)
        if (prefixOf(p.mountPoint) != replaced) packages.push_back(std::move(p));
    std::vector<std::string> prefixes{"app"};
    for (const ResourcePackage& p : packages)
        if (std::ranges::find(prefixes, prefixOf(p.mountPoint)) == prefixes.end())
            prefixes.emplace_back(prefixOf(p.mountPoint));

    EngineConfig cfg;
    Resources& res = cfg.resources;
    // Bottom of the stack: what the executable carries (nothing for a package that isn't embedded).
    for (const ResourcePackage& p : packages)
        if (p.files) res.mount(p.mountPoint, p.files);
    // Archives next to the executable override embedded files, and so do those in an Android app's assets (where the
    // executable is the system's app process, with nothing of the app next to it). A packed package
    // (IMLUI_PACK_RESOURCES=ON: no files, no source folder) has nothing else: its own archive must be there (by name:
    // the library's imlui.pak at imlui:/ doesn't hold a skin's files at imlui:/fonts/). A package made by hand, which
    // names no archive, needs one whose mount point holds its own.
    std::vector<std::string> pakPoints;
    std::vector<std::string> pakNames;
    mountPaks(res, exeDir, replaced, &pakPoints, &pakNames);
    mountAssetPaks(res, replaced, &pakPoints, &pakNames);
    for (std::string& name : pakNames)
        name = lowerAscii(name);
    for (const ResourcePackage& p : packages) {
        if (p.files || !p.sourceDir.empty()) continue;
        const bool provided =
            p.archive.empty()
                ? std::ranges::any_of(pakPoints, [&](const std::string& at) { return p.mountPoint.starts_with(at); })
                : std::ranges::contains(pakNames, lowerAscii(p.archive));
        if (!provided) {
            if constexpr (platform::hasAppAssets)
                log::error("the files of {} are packed (IMLUI_PACK_RESOURCES=ON), but no .pak archive in the app's "
                           "assets provides them",
                           p.mountPoint);
            else
                log::error("the files of {} are packed (IMLUI_PACK_RESOURCES=ON), but no .pak archive next to the "
                           "executable in '{}' provides them",
                           p.mountPoint, pathToUtf8Lossy(exeDir));
        }
    }
    // Loose files next to the executable override both: <exe folder>/<prefix>/ at <prefix>:/.
    for (const std::string& prefix : prefixes)
        if (prefix != replaced && isDirectory(exeDir / prefix))
            res.mount(prefix + ":/", std::make_shared<DirectoryMount>(exeDir / prefix));
    // Dev builds: the folders the files were embedded from, on top, so editing them hot-reloads. A package that
    // isn't embedded (IMLUI_EMBED_RESOURCES=OFF) has only its folder, which is then always mounted.
    const bool devPaths = environment("IMLUI_DEV_PATHS") != "0";
    for (const ResourcePackage& p : packages) {
        if (p.files && (!devPaths || p.sourceDir.empty())) continue;
        if (p.sourceDir.empty()) continue; // packed: its archive, checked above
        const fs::path dir = pathFromUtf8(p.sourceDir);
        // Only what the manifest selects, as embedded: a file the build wouldn't ship fails in development too.
        if (isDirectory(dir))
            res.mount(p.mountPoint, std::make_shared<DirectoryMount>(dir, p.selection));
        else if (!p.files)
            log::error("the files of {} aren't embedded in this build (IMLUI_EMBED_RESOURCES=OFF) and their source "
                       "folder '{}' doesn't exist",
                       p.mountPoint, p.sourceDir);
    }
    // A script named on the command line is always mounted, so a missing one is reported where it was looked for.
    if (scriptArg) {
        const fs::path script = resolveScript(*scriptIt, exeDir); // UTF-16 on Windows: any file name works
        res.mount("app:/", std::make_shared<DirectoryMount>(script.parent_path()));
        // Any folder, possibly huge: hot reload watches what the script reads instead of walking it.
        cfg.unscannedPrefixes.emplace_back("app");
        if (std::optional<std::string> name = pathToUtf8(script.filename())) {
            cfg.entry = "app:/" + *name;
        } else {
            // A resource name is UTF-8: this one can't be loaded. The engine then reports it missing, under its name
            // as shown here.
            cfg.entry = "app:/" + pathToUtf8Lossy(script.filename());
            log::error("can't load the script '{}': its file name isn't valid Unicode (an unpaired surrogate)",
                       pathToUtf8Lossy(script));
        }
    }

    if (const std::string frames = environment("IMLUI_EXIT_AFTER_FRAMES"); !frames.empty())
        cfg.exitAfterFrames = std::max(0, std::atoi(frames.c_str()));
    if (const std::string renderer = environment("IMLUI_RENDERER"); !renderer.empty()) {
        cfg.renderer = platform::parseGraphicsApi(renderer);
        if (!cfg.renderer) log::warn("IMLUI_RENDERER: unknown renderer '{}' (ignored)", renderer);
    }
    cfg.backend = backend.empty() ? environment("IMLUI_BACKEND") : pathToUtf8Lossy(backend);
    cfg.luaDefinitions = std::move(luaDefinitions);
    cfg.storageDir = environmentPath("IMLUI_STORAGE_DIR");
    cfg.scriptArguments = std::move(scriptArguments);
    cfg.screenshot = std::move(screenshot);
    if (!screenshotAfter.empty()) {
        const std::string text = pathToUtf8Lossy(screenshotAfter);
        double seconds = -1.0;
        const auto [end, failure] = std::from_chars(text.data(), text.data() + text.size(), seconds);
        if (failure == std::errc{} && end == text.data() + text.size() && seconds >= 0.0)
            cfg.screenshotAfter = seconds;
        else
            log::warn("--screenshot-after: '{}' isn't a number of seconds (ignored)", text);
    }
    return cfg;
}

void applyMemoryOverlayEnvironment(EngineConfig& config) {
    const std::string value = environment("IMLUI_MEMORY_OVERLAY");
    if (value.empty()) return;
    if (value == "0") {
        config.memoryDiagnostics = false;
    } else if (value == "1") {
        config.memoryDiagnostics = true;
    } else if (value == "open") {
        config.memoryDiagnostics = true;
        config.memoryOverlayOpen = true;
    } else {
        log::warn("IMLUI_MEMORY_OVERLAY: unknown value '{}' (0, 1 or open; ignored)", value);
    }
}

} // namespace imlui
