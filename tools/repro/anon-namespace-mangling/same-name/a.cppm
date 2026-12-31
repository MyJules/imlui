// a.cppm
export module a;
namespace { struct T { T() {} ~T() {} int v = 0; }; T s; }
export int f_a() { return s.v; }
