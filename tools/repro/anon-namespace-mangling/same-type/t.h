// t.h
extern "C" int printf(const char *, ...);
struct T {
  T() { printf("ctor %p\n", (void *)this); }
  ~T() { printf("dtor %p\n", (void *)this); }
  int v = 0;
};
