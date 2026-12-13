export module data;
import std;
export namespace lib {
class ResourceData {
    explicit ResourceData(std::span<const std::byte> bytes, std::shared_ptr<const void> owner = {});
};
} // namespace lib
