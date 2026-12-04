// Module wrapper around what the OS tells about the process's memory. OS headers only in this file.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h> // GetProcessMemoryInfo (K32GetProcessMemoryInfo in kernel32)
#elif defined(__linux__) && !defined(__ANDROID__)
#include <malloc.h> // mallinfo2 (glibc 2.33+, when __GLIBC__ says the C library is glibc)
#endif

export module imlui.platform.memory;

import std;

export namespace imlui::platform {

/// The process's private bytes (committed memory no other process shares: what Task Manager calls its commit size;
/// on Linux, which commits lazily, the anonymous memory in RAM or in swap: RssAnon + VmSwap of /proc/self/status);
/// nullopt where the OS can't tell.
[[nodiscard]] std::optional<std::size_t> privateBytes();
/// The process's private working set (its private pages in physical memory: Task Manager's "Memory" column; on Linux
/// RssAnon); nullopt where the OS can't tell.
[[nodiscard]] std::optional<std::size_t> privateWorkingSet();
/// The bytes allocated in the process's heaps now (every heap: the C runtime's, which `new` and `malloc` use, and the
/// ones libraries and drivers made; with glibc, malloc's arenas and the blocks it maps on their own: mallinfo2), without
/// the heaps' free and overhead space: what the program holds there, apart from how fragmented the heaps are. nullopt
/// where the OS can't tell. Walks the heap list: a few times a second, not per frame.
[[nodiscard]] std::optional<std::size_t> heapBytes();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

#if defined(__linux__)
/// The fields `names` of /proc/self/status ("RssAnon:     1234 kB"), in bytes, in the order asked; nullopt when the
/// file can't be read or lacks one of them (a kernel before 4.5 has no RssAnon).
template <std::size_t N>
std::optional<std::array<std::size_t, N>> procStatus(const std::array<std::string_view, N>& names) {
    std::ifstream in{"/proc/self/status"};
    std::array<std::optional<std::size_t>, N> found{};
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const auto it = std::ranges::find(names, std::string_view{line}.substr(0, colon));
        if (it == names.end()) continue;
        const std::size_t start = line.find_first_not_of(" \t", colon + 1);
        if (start == std::string::npos) return std::nullopt;
        std::size_t kib = 0;
        if (std::from_chars(line.data() + start, line.data() + line.size(), kib).ec != std::errc{})
            return std::nullopt;
        found[static_cast<std::size_t>(it - names.begin())] = kib * 1024;
    }
    std::array<std::size_t, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        if (!found[i]) return std::nullopt;
        out[i] = *found[i];
    }
    return out;
}
#endif

} // namespace

std::optional<std::size_t> privateBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof counters;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                              sizeof counters))
        return std::nullopt;
    return counters.PrivateUsage;
#elif defined(__linux__)
    const auto fields = procStatus<2>({"RssAnon", "VmSwap"});
    if (!fields) return std::nullopt;
    return (*fields)[0] + (*fields)[1];
#else
    return std::nullopt;
#endif
}

std::optional<std::size_t> privateWorkingSet() {
#if defined(_WIN32)
    // PROCESS_MEMORY_COUNTERS_EX2 (Windows 10 1809 and later): an older system fails the call, so nullopt there.
    PROCESS_MEMORY_COUNTERS_EX2 counters{};
    counters.cb = sizeof counters;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                              sizeof counters))
        return std::nullopt;
    return counters.PrivateWorkingSetSize;
#elif defined(__linux__)
    const auto fields = procStatus<1>({"RssAnon"});
    if (!fields) return std::nullopt;
    return (*fields)[0];
#else
    return std::nullopt;
#endif
}

std::optional<std::size_t> heapBytes() {
#if defined(_WIN32)
    std::array<HANDLE, 64> heaps{};
    const DWORD count = GetProcessHeaps(static_cast<DWORD>(heaps.size()), heaps.data());
    if (count == 0 || count > heaps.size()) return std::nullopt; // more heaps than room: not a total
    std::size_t total = 0;
    for (DWORD i = 0; i < count; ++i) {
        HEAP_SUMMARY summary{};
        summary.cb = sizeof summary;
        if (HeapSummary(heaps[i], 0, &summary)) total += summary.cbAllocated;
    }
    return total;
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
    // malloc's arenas (the bytes in use) and the blocks it mapped on their own. A library that maps memory itself (a
    // GL driver) isn't counted: privateBytes() sees it.
    const struct mallinfo2 info = mallinfo2();
    return info.uordblks + info.hblkhd;
#else
    return std::nullopt;
#endif
}

} // namespace imlui::platform
