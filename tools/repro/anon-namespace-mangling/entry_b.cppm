// Module b: a type in an anonymous namespace, named as module a's is, used in a std::vector.
module;
#include <vector>
export module entry_b;
export int count_b();
module :private;
namespace {
struct Entry {
    int value;
};
std::vector<Entry> entries_b;
} // namespace
int count_b() {
    entries_b.push_back({1});
    return static_cast<int>(entries_b.size());
}
