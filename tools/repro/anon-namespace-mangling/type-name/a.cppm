// a.cppm
module;
#include <vector>
export module a;
namespace { struct Entry { int value; }; std::vector<Entry> entries_a; }
export int f_a() { return static_cast<int>(entries_a.size()); }
