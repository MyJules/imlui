// m.cppm
module;
#include <cstdio>
export module m;
static int s = std::puts("init");
export int f() { return s < 0; }
