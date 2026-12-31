// b.cppm
export module b;
namespace { struct T { T() {} ~T() {} int v = 0; }; T s; }
export int f_b() { return s.v; }
