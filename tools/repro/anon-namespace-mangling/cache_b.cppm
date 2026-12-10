// Module b: a variable in an anonymous namespace, of the same name and type as module a's.
module;
#include <map>
export module cache_b;
export int count_b();
module :private;
namespace {
std::map<int, int> cache;
} // namespace
int count_b() {
    cache[1] = 1;
    return static_cast<int>(cache.size());
}
