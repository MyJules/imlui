// b.cppm
module;
#include <vector>
export module b;
namespace { struct Entry { int value; }; std::vector<Entry> entries_b; }
export int f_b() { return static_cast<int>(entries_b.size()); }
