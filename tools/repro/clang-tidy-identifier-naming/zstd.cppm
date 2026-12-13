export module zstd;
import std;
export namespace zstd {
[[nodiscard]] bool decompress(std::span<const std::byte> frame, std::span<std::byte> out);
} // namespace zstd
