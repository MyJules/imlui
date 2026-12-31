// a.cppm
module;
#include "t.h"
export module a;
namespace { T s; }
export int f_a() { return s.v; }
