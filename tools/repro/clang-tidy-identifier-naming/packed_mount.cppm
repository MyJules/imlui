export module packed_mount;
import std;
import zstd;
import log_mod;
import mount;
export namespace lib {
class PackedMount : public Mount {
    using Buffer = std::shared_ptr<const std::vector<std::byte>>;
};
} // namespace lib
