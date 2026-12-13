export module mount;
import std;
export import data;
export namespace lib {
class Mount {
    [[nodiscard]] virtual std::vector<std::string> listFiles(std::string_view path) const;
};
} // namespace lib
