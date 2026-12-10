// Module a: a variable in an anonymous namespace, of the same name and type as module b's.
module;
#include <map>
export module cache_a;
export int count_a();
module :private;
namespace {
std::map<int, int> cache;
} // namespace
int count_a() {
    cache[1] = 1;
    return static_cast<int>(cache.size());
}
