// b.cppm
module;
#include "t.h"
export module b;
namespace { T s; }
export int f_b() { return s.v; }
