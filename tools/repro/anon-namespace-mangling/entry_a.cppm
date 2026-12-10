// Module a: a type in an anonymous namespace, named as module b's is, used in a std::vector.
module;
#include <vector>
export module entry_a;
export int count_a();
module :private;
namespace {
struct Entry {
    int value;
};
std::vector<Entry> entries_a;
} // namespace
int count_a() {
    entries_a.push_back({1});
    return static_cast<int>(entries_a.size());
}
