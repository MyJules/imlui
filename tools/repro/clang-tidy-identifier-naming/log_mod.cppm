module;
#include <atomic>
#include <utility>
namespace spdlog {
namespace details {
struct null_mutex {
    void lock() const {}
    void unlock() const {}
};
}
}
#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <type_traits>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <type_traits>
#pragma clang diagnostic push
namespace fmt { inline namespace v11 {
template <bool B, typename T = void>
using enable_if_t = typename std::enable_if<B, T>::type;
template <bool B, typename T, typename F>
using conditional_t = typename std::conditional<B, T, F>::type;
template <bool B> using bool_constant = std::integral_constant<bool, B>;
template <typename T>
using remove_reference_t = typename std::remove_reference<T>::type;
template <typename T>
using remove_const_t = typename std::remove_const<T>::type;
template <typename T>
using remove_cvref_t = typename std::remove_cv<remove_reference_t<T>>::type;
template <typename T>
using make_unsigned_t = typename std::make_unsigned<T>::type;
template <typename T>
using underlying_t = typename std::underlying_type<T>::type;
template <typename T> using decay_t = typename std::decay<T>::type;
using nullptr_t = decltype(nullptr);
template <typename...> struct void_t_impl {
  using type = void;
};
template <typename... T> using void_t = typename void_t_impl<T...>::type;
struct monostate {
  constexpr monostate() {}
};
template <typename T> constexpr auto min_of(T a, T b) -> T {
  return a < b ? a : b;
}
template <typename T> constexpr auto max_of(T a, T b) -> T {
  return a > b ? a : b;
}
namespace detail {
template <typename... T> constexpr void ignore_unused(const T&...) {}
constexpr auto is_constant_evaluated(bool default_value = false) noexcept
    -> bool {
  ignore_unused(default_value);
  return std::is_constant_evaluated();
}
template <typename T> inline __attribute__((always_inline)) constexpr auto const_check(T val) -> T {
  return val;
}
                     void assert_fail(const char* file, int line,
                                      const char* message);
enum class int128_opt {};
enum class uint128_opt {};
inline auto map(int128_opt) -> monostate { return {}; }
inline auto map(uint128_opt) -> monostate { return {}; }
#pragma clang diagnostic ignored "-Wbit-int-extension"
template <int N> using bitint = _BitInt(N);
template <int N> using ubitint = unsigned _BitInt(N);
template <typename Int>
constexpr auto to_unsigned(Int value) -> make_unsigned_t<Int> {
  ((std::is_unsigned<Int>::value || value >= 0) ? (void)0 : fmt::detail::assert_fail("base.h", 438, ("negative value")));
  return static_cast<make_unsigned_t<Int>>(value);
}
template <typename Char>
using unsigned_char = conditional_t<sizeof(Char) == 1, unsigned char, unsigned>;
template <typename T, typename Enable = void>
struct is_std_string_like : std::false_type {};
template <typename T>
struct is_std_string_like<T, void_t<decltype(std::declval<T>().find_first_of(
                                 typename T::value_type(), 0))>>
    : std::is_convertible<decltype(std::declval<T>().data()),
                          const typename T::value_type*> {};
enum { is_utf8_enabled = "\u00A7"[1] == '\xA7' };
enum { use_utf8 = !1 || is_utf8_enabled };
static_assert(!1 || use_utf8,
              "Unicode support requires compiling with /utf-8");
template <typename T> constexpr const char* narrow(const T*) { return nullptr; }
constexpr inline __attribute__((always_inline)) const char* narrow(const char* s) { return s; }
template <typename Char>
constexpr auto compare(const Char* s1, const Char* s2, std::size_t n)
    -> int {
  if (!is_constant_evaluated() && sizeof(Char) == 1) return memcmp(s1, s2, n);
  for (; n != 0; ++s1, ++s2, --n) {
    if (*s1 < *s2) return -1;
    if (*s1 > *s2) return 1;
  }
  return 0;
}
namespace adl {
using namespace std;
template <typename Container>
auto invoke_back_inserter()
    -> decltype(back_inserter(std::declval<Container&>()));
}
template <typename It, typename Enable = std::true_type>
struct is_back_insert_iterator : std::false_type {};
template <typename It>
struct is_back_insert_iterator<
    It, bool_constant<std::is_same<
            decltype(adl::invoke_back_inserter<typename It::container_type>()),
            It>::value>> : std::true_type {};
template <typename OutputIt>
inline constexpr auto get_container(OutputIt it) ->
    typename OutputIt::container_type& {
  struct accessor : OutputIt {
    constexpr accessor(OutputIt base) : OutputIt(base) {}
    using OutputIt::container;
  };
  return *accessor(it).container;
}
}
template <typename Char> class basic_string_view {
 private:
  const Char* data_;
  size_t size_;
 public:
  using value_type = Char;
  using iterator = const Char*;
  constexpr basic_string_view() noexcept : data_(nullptr), size_(0) {}
  constexpr basic_string_view(const Char* s, size_t count) noexcept
      : data_(s), size_(count) {}
  constexpr basic_string_view(nullptr_t) = delete;
  constexpr basic_string_view(const Char* s) : data_(s) {
    if (std::is_same<Char, char>::value && !detail::is_constant_evaluated()) {
      size_ = __builtin_strlen(detail::narrow(s));
      return;
    }
    size_t len = 0;
    while (*s++) ++len;
    size_ = len;
  }
  template <typename S,
            fmt::enable_if_t<(detail::is_std_string_like<S>::value&& std::is_same< typename S::value_type, Char>::value), int> = 0>
  constexpr basic_string_view(const S& s) noexcept
      : data_(s.data()), size_(s.size()) {}
  constexpr auto data() const noexcept -> const Char* { return data_; }
  constexpr auto size() const noexcept -> size_t { return size_; }
  constexpr auto begin() const noexcept -> iterator { return data_; }
  constexpr auto end() const noexcept -> iterator { return data_ + size_; }
};
using string_view = basic_string_view<char>;
template <typename T> struct is_xchar : std::false_type {};
template <> struct is_xchar<wchar_t> : std::true_type {};
template <> struct is_xchar<char16_t> : std::true_type {};
template <> struct is_xchar<char32_t> : std::true_type {};
template <> struct is_xchar<char8_t> : std::true_type {};
template <typename T> struct is_char : is_xchar<T> {};
template <> struct is_char<char> : std::true_type {};
template <typename T> class basic_appender;
using appender = basic_appender<char>;
template <typename T> struct is_contiguous : std::false_type {};
class context;
template <typename OutputIt, typename Char> class generic_context;
template <typename Char> class parse_context;
template <typename Char> using basic_format_parse_context = parse_context<Char>;
using format_parse_context = parse_context<char>;
template <typename OutputIt, typename Char>
using basic_format_context =
    conditional_t<std::is_same<OutputIt, appender>::value, context,
                  generic_context<OutputIt, Char>>;
using format_context = context;
template <typename Char>
using buffered_context =
    conditional_t<std::is_same<Char, char>::value, context,
                  generic_context<basic_appender<Char>, Char>>;
template <typename Context> class basic_format_arg;
template <typename Context> class basic_format_args;
using format_args = basic_format_args<context>;
template <typename T, typename Char = char, typename Enable = void>
struct formatter {
  formatter() = delete;
};
                     void report_error(const char* message);
enum class presentation_type : unsigned char {
  none = 0,
  debug = 1,
  string = 2,
  dec = 3,
  hex,
  oct,
  bin,
  chr,
  pointer = 3,
  exp = 1,
  fixed,
  general,
  hexfloat
};
enum class align { none, left, right, center, numeric };
enum class sign { none, minus, plus, space };
enum class arg_id_kind { none, index, name };
class basic_specs {
 private:
  enum : unsigned {
    type_mask = 0x00007,
    align_mask = 0x00038,
    width_mask = 0x000C0,
    precision_mask = 0x00300,
    sign_mask = 0x00C00,
    uppercase_mask = 0x01000,
    alternate_mask = 0x02000,
    localized_mask = 0x04000,
    fill_size_mask = 0x38000,
    align_shift = 3,
    width_shift = 6,
    precision_shift = 8,
    sign_shift = 10,
    fill_size_shift = 15,
    max_fill_size = 4
  };
  unsigned data_ = 1 << fill_size_shift;
  static_assert(sizeof(basic_specs::data_) * 8 >= 18, "");
  char fill_data_[max_fill_size] = {' '};
  constexpr void set_fill_size(size_t size) {
    data_ = (data_ & ~fill_size_mask) |
            (static_cast<unsigned>(size) << fill_size_shift);
  }
 public:
  constexpr auto type() const -> presentation_type {
    return static_cast<presentation_type>(data_ & type_mask);
  }
  constexpr void set_type(presentation_type t) {
    data_ = (data_ & ~type_mask) | static_cast<unsigned>(t);
  }
  constexpr auto align() const -> align {
    return static_cast<fmt::align>((data_ & align_mask) >> align_shift);
  }
  constexpr void set_align(fmt::align a) {
    data_ = (data_ & ~align_mask) | (static_cast<unsigned>(a) << align_shift);
  }
  constexpr auto dynamic_width() const -> arg_id_kind {
    return static_cast<arg_id_kind>((data_ & width_mask) >> width_shift);
  }
  constexpr void set_dynamic_width(arg_id_kind w) {
    data_ = (data_ & ~width_mask) | (static_cast<unsigned>(w) << width_shift);
  }
  constexpr auto dynamic_precision() const -> arg_id_kind {
    return static_cast<arg_id_kind>((data_ & precision_mask) >>
                                    precision_shift);
  }
  constexpr void set_dynamic_precision(arg_id_kind p) {
    data_ = (data_ & ~precision_mask) |
            (static_cast<unsigned>(p) << precision_shift);
  }
  constexpr bool dynamic() const {
    return (data_ & (width_mask | precision_mask)) != 0;
  }
  constexpr auto sign() const -> sign {
    return static_cast<fmt::sign>((data_ & sign_mask) >> sign_shift);
  }
};
struct format_specs : basic_specs {
  int width;
  int precision;
  constexpr format_specs() : width(0), precision(-1) {}
};
template <typename Char = char> class parse_context {
 private:
  basic_string_view<Char> fmt_;
  int next_arg_id_;
  enum { use_constexpr_cast = !0 || 0 >= 1200 };
  constexpr void do_check_arg_id(int arg_id);
 public:
  using char_type = Char;
  using iterator = const Char*;
  constexpr explicit parse_context(basic_string_view<Char> fmt,
                                   int next_arg_id = 0)
      : fmt_(fmt), next_arg_id_(next_arg_id) {}
  constexpr auto begin() const noexcept -> iterator { return fmt_.begin(); }
  constexpr void check_arg_id(basic_string_view<Char>) {
    next_arg_id_ = -1;
  }
  constexpr void check_dynamic_spec(int arg_id);
};
namespace detail {
template <typename Char, fmt::enable_if_t<(is_char<Char>::value), int> = 0>
constexpr auto to_string_view(const Char* s) -> basic_string_view<Char> {
  return s;
}
template <typename T, fmt::enable_if_t<(is_std_string_like<T>::value), int> = 0>
constexpr auto to_string_view(const T& s)
    -> basic_string_view<typename T::value_type> {
  return s;
}
template <typename Char>
constexpr auto to_string_view(basic_string_view<Char> s)
    -> basic_string_view<Char> {
  return s;
}
template <typename T, typename Enable = void>
struct has_to_string_view : std::false_type {};
template <typename T>
struct has_to_string_view<
    T, void_t<decltype(detail::to_string_view(std::declval<T>()))>>
    : std::true_type {};
template <typename S,
          typename V = decltype(detail::to_string_view(std::declval<S>()))>
using char_t = typename V::value_type;
enum class type {
  none_type,
  int_type,
  uint_type,
  long_long_type,
  ulong_long_type,
  int128_type,
  uint128_type,
  bool_type,
  char_type,
  last_integer_type = char_type,
  float_type,
  double_type,
  long_double_type,
  last_numeric_type = long_double_type,
  cstring_type,
  string_type,
  pointer_type,
  custom_type
};
template <typename T, typename Char>
struct type_constant : std::integral_constant<type, type::custom_type> {};
template <typename Char> struct type_constant<int, Char> : std::integral_constant<type, type::int_type> {};
template <typename Char> struct type_constant<unsigned, Char> : std::integral_constant<type, type::uint_type> {};
template <typename Char> struct type_constant<long long, Char> : std::integral_constant<type, type::long_long_type> {};
template <typename Char> struct type_constant<unsigned long long, Char> : std::integral_constant<type, type::ulong_long_type> {};
template <typename Char> struct type_constant<int128_opt, Char> : std::integral_constant<type, type::int128_type> {};
struct view {};
template <typename T, typename Enable = std::true_type>
struct is_view : std::false_type {};
template <typename T>
struct is_view<T, bool_constant<sizeof(T) != 0>> : std::is_base_of<view, T> {};
template <typename Char, typename T> struct named_arg;
template <typename T> struct is_named_arg : std::false_type {};
template <typename T> struct is_static_named_arg : std::false_type {};
template <typename Char, typename T>
struct is_named_arg<named_arg<Char, T>> : std::true_type {};
template <typename Char, typename T> struct named_arg : view {
  const Char* name;
  const T& value;
  named_arg(const Char* n, const T& v) : name(n), value(v) {}
  static_assert(!is_named_arg<T>::value, "nested named arguments");
};
template <bool B = false> constexpr auto count() -> int { return B ? 1 : 0; }
template <bool B1, bool B2, bool... Tail> constexpr auto count() -> int {
  return (B1 ? 1 : 0) + count<B2, Tail...>();
}
template <typename... Args> constexpr auto count_named_args() -> int {
  return count<is_named_arg<Args>::value...>();
}
template <typename... Args> constexpr auto count_static_named_args() -> int {
  return count<is_static_named_arg<Args>::value...>();
}
template <typename Char> struct named_arg_info {
  const Char* name;
  int id;
};
template <typename Char>
constexpr void check_for_duplicate(named_arg_info<Char>* named_args,
                                       int named_arg_index,
                                       basic_string_view<Char> arg_name) {
  for (int i = 0; i < named_arg_index; ++i) {
    if (named_args[i].name == arg_name) report_error("duplicate named arg");
  }
}
template <typename Char, typename T, fmt::enable_if_t<(!is_named_arg<T>::value), int> = 0>
void init_named_arg(named_arg_info<Char>*, int& arg_index, int&, const T&) {
  ++arg_index;
}
template <typename Char, typename T, fmt::enable_if_t<(is_named_arg<T>::value), int> = 0>
void init_named_arg(named_arg_info<Char>* named_args, int& arg_index,
                    int& named_arg_index, const T& arg) {
  check_for_duplicate<Char>(named_args, named_arg_index, arg.name);
  named_args[named_arg_index++] = {arg.name, arg_index++};
}
template <typename T, typename Char,
          fmt::enable_if_t<(!is_static_named_arg<T>::value), int> = 0>
constexpr void init_static_named_arg(named_arg_info<Char>*, int& arg_index,
                                         int&) {
  ++arg_index;
}
template <typename T, typename Char,
          fmt::enable_if_t<(is_static_named_arg<T>::value), int> = 0>
constexpr void init_static_named_arg(named_arg_info<Char>* named_args,
                                         int& arg_index, int& named_arg_index) {
  check_for_duplicate<Char>(named_args, named_arg_index, T::name);
  named_args[named_arg_index++] = {T::name, arg_index++};
}
enum { long_short = sizeof(long) == sizeof(int) && 1 };
using long_type = conditional_t<long_short, int, long long>;
using ulong_type = conditional_t<long_short, unsigned, unsigned long long>;
template <typename T>
using format_as_result =
    remove_cvref_t<decltype(format_as(std::declval<const T&>()))>;
template <typename T>
using format_as_member_result =
    remove_cvref_t<decltype(formatter<T>::format_as(std::declval<const T&>()))>;
template <typename T, typename Enable = std::true_type>
struct use_format_as : std::false_type {};
template <typename T, typename Enable = std::true_type>
struct use_format_as_member : std::false_type {};
template <typename T>
struct use_format_as<
    T, bool_constant<std::is_arithmetic<format_as_result<T>>::value>>
    : std::true_type {};
template <typename T>
struct use_format_as_member<
    T, bool_constant<std::is_arithmetic<format_as_member_result<T>>::value>>
    : std::true_type {};
template <typename T, typename U = remove_const_t<T>>
using use_formatter =
    bool_constant<(std::is_class<T>::value || std::is_enum<T>::value ||
                   std::is_union<T>::value || std::is_array<T>::value) &&
                  !has_to_string_view<T>::value && !is_named_arg<T>::value &&
                  !use_format_as<T>::value && !use_format_as_member<U>::value>;
template <typename Char, typename T, typename U = remove_const_t<T>>
auto has_formatter_impl(T* p, buffered_context<Char>* ctx = nullptr)
    -> decltype(formatter<U, Char>().format(*p, *ctx), std::true_type());
template <typename Char> auto has_formatter_impl(...) -> std::false_type;
template <typename T, typename Char> constexpr auto has_formatter() -> bool {
  return decltype(has_formatter_impl<Char>(static_cast<T*>(nullptr)))::value;
}
template <typename Char> struct type_mapper {
  static auto map(signed char) -> int;
  static auto map(unsigned char) -> unsigned;
  static auto map(volatile void*) -> const void*;
  static auto map(const volatile void*) -> const void*;
  static auto map(nullptr_t) -> const void*;
  template <typename T, fmt::enable_if_t<(std::is_pointer<T>::value || std::is_member_pointer<T>::value), int> = 0>
  static auto map(const T&) -> void;
  template <typename T, fmt::enable_if_t<(use_format_as<T>::value), int> = 0>
  static auto map(const T& x) -> decltype(map(format_as(x)));
  template <typename T, fmt::enable_if_t<(use_format_as_member<T>::value), int> = 0>
  static auto map(const T& x) -> decltype(map(formatter<T>::format_as(x)));
  template <typename T, fmt::enable_if_t<(use_formatter<T>::value), int> = 0>
  static auto map(T&) -> conditional_t<has_formatter<T, Char>(), T&, void>;
  template <typename T, fmt::enable_if_t<(is_named_arg<T>::value), int> = 0>
  static auto map(const T& named_arg) -> decltype(map(named_arg.value));
};
template <typename T, typename Char>
using mapped_t = decltype(detail::type_mapper<Char>::map(std::declval<T&>()));
template <typename T, typename Char = char>
using mapped_type_constant = type_constant<mapped_t<T, Char>, Char>;
template <typename T, typename Context,
          type TYPE =
              mapped_type_constant<T, typename Context::char_type>::value>
using stored_type_constant = std::integral_constant<
    type, Context::builtin_types || TYPE == type::int_type ? TYPE
                                                           : type::custom_type>;
template <typename Char>
class compile_parse_context : public parse_context<Char> {
 private:
  int num_args_;
  const type* types_;
  using base = parse_context<Char>;
 public:
  constexpr explicit compile_parse_context(basic_string_view<Char> fmt,
                                               int num_args, const type* types,
                                               int next_arg_id = 0)
      : base(fmt, next_arg_id), num_args_(num_args), types_(types) {}
  constexpr auto num_args() const -> int { return num_args_; }
  constexpr auto arg_type(int id) const -> type { return types_[id]; }
  constexpr auto next_arg_id() -> int {
    int id = base::next_arg_id();
    if (id >= num_args_) report_error("argument not found");
    return id;
  }
  constexpr void check_arg_id(int id) {
    base::check_arg_id(id);
    if (id >= num_args_) report_error("argument not found");
  }
  using base::check_arg_id;
  constexpr void check_dynamic_spec(int arg_id) {
    ignore_unused(arg_id);
    if (arg_id < num_args_ && types_ && !is_integral_type(types_[arg_id]))
      report_error("width/precision is not integer");
  }
};
template <typename Char> union arg_ref {
  constexpr arg_ref(int idx = 0) : index(idx) {}
  constexpr arg_ref(basic_string_view<Char> n) : name(n) {}
  int index;
  basic_string_view<Char> name;
};
template <typename Char = char> struct dynamic_format_specs : format_specs {
  arg_ref<Char> width_ref;
  arg_ref<Char> precision_ref;
};
template <typename Char, fmt::enable_if_t<(std::is_integral<Char>::value), int> = 0>
constexpr auto to_ascii(Char c) -> char {
  return c <= 0xff ? static_cast<char>(c) : '\0';
}
template <typename Char>
constexpr auto code_point_length(const Char* begin) -> int {
  if (const_check(sizeof(Char) != 1)) return 1;
  auto c = static_cast<unsigned char>(*begin);
  return static_cast<int>((0x3a55000000000000ull >> (2 * (c >> 3))) & 3) + 1;
}
template <typename Char>
constexpr inline auto parse_align(char c) -> align {
  switch (c) {
  case '<': return align::left;
  case '>': return align::right;
  case '^': return align::center;
  }
  return align::none;
}
template <typename Char> constexpr auto is_name_start(Char c) -> bool {
  return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || c == '_';
}
template <typename Char, typename Handler>
constexpr auto parse_arg_id(const Char* begin, const Char* end,
                                Handler&& handler) -> const Char* {
  Char c = *begin;
  if (c >= '0' && c <= '9') {
    int index = 0;
    if (c != '0')
      index = parse_nonnegative_int(begin, end, 2147483647);
    else
      ++begin;
    if (begin == end || (*begin != '}' && *begin != ':'))
      report_error("invalid format string");
    else
      handler.on_index(index);
    return begin;
  }
  if (2 > 1 || !is_name_start(c)) {
    report_error("invalid format string");
    return begin;
  }
}
struct compile_string {};
template <typename T, typename Char>
__attribute__((visibility("hidden")))
constexpr auto invoke_parse(parse_context<Char>& ctx) -> const Char* {
  using mapped_type = remove_cvref_t<mapped_t<T, Char>>;
  constexpr bool formattable =
      std::is_constructible<formatter<mapped_type, Char>>::value;
  if (!formattable) return ctx.begin();
  using formatted_type = conditional_t<formattable, mapped_type, int>;
  return formatter<formatted_type, Char>().parse(ctx);
}
template <typename... T> struct arg_pack {};
template <typename Char, int NUM_ARGS, int NUM_NAMED_ARGS, bool DYNAMIC_NAMES>
class format_string_checker {
 private:
  type types_[max_of(1, NUM_ARGS)];
  named_arg_info<Char> named_args_[max_of(1, NUM_NAMED_ARGS)];
  compile_parse_context<Char> context_;
  using parse_func = auto (*)(parse_context<Char>&) -> const Char*;
  parse_func parse_funcs_[max_of(1, NUM_ARGS)];
 public:
  template <typename... T>
  constexpr explicit format_string_checker(basic_string_view<Char> fmt,
                                               arg_pack<T...>)
      : types_{mapped_type_constant<T, Char>::value...},
        named_args_{},
        context_(fmt, NUM_ARGS, types_),
        parse_funcs_{&invoke_parse<T, Char>...} {
    int arg_index = 0, named_arg_index = 0;
    using unused = int[]; (void)unused { 0, (init_static_named_arg<T>(named_args_, arg_index, named_arg_index), 0)... };
    ignore_unused(arg_index, named_arg_index);
  }
  constexpr void on_text(const Char*, const Char*) {}
  constexpr auto on_arg_id() -> int { return context_.next_arg_id(); }
  constexpr auto on_arg_id(int id) -> int {
    context_.check_arg_id(id);
    return id;
  }
  constexpr auto on_arg_id(basic_string_view<Char> id) -> int {
    for (int i = 0; i < NUM_NAMED_ARGS; ++i) {
      if (named_args_[i].name == id) return named_args_[i].id;
    }
    if (!DYNAMIC_NAMES) on_error("argument not found");
    return -1;
  }
  constexpr void on_replacement_field(int id, const Char* begin) {
    on_format_specs(id, begin, begin);
  }
  constexpr auto on_format_specs(int id, const Char* begin, const Char* end)
      -> const Char* {
    context_.advance_to(begin);
    if (id >= 0 && id < NUM_ARGS) return parse_funcs_[id](context_);
    for (int bracket_count = 0;
         begin != end && (bracket_count > 0 || *begin != '}'); ++begin) {
      if (*begin == '{')
        ++bracket_count;
      else if (*begin == '}')
        --bracket_count;
    }
    return begin;
  }
               constexpr void on_error(const char* message) {
    report_error(message);
  }
};
template <typename T> class buffer {
 private:
  T* ptr_;
  size_t size_;
  size_t capacity_;
  using grow_fun = void (*)(buffer& buf, size_t capacity);
  grow_fun grow_;
 protected:
#pragma warning(suppress: 26495)
  constexpr buffer(grow_fun grow, size_t sz) noexcept
      : size_(sz), capacity_(sz), grow_(grow) {}
  constexpr buffer(grow_fun grow, T* p = nullptr, size_t sz = 0,
                   size_t cap = 0) noexcept
      : ptr_(p), size_(sz), capacity_(cap), grow_(grow) {}
  constexpr ~buffer() = default;
  buffer(buffer&&) = default;
  constexpr void set(T* buf_data, size_t buf_capacity) noexcept {
    ptr_ = buf_data;
    capacity_ = buf_capacity;
  }
 public:
  using value_type = T;
  using const_reference = const T&;
  buffer(const buffer&) = delete;
  void operator=(const buffer&) = delete;
  auto begin() noexcept -> T* { return ptr_; }
  auto end() noexcept -> T* { return ptr_ + size_; }
  auto begin() const noexcept -> const T* { return ptr_; }
  auto end() const noexcept -> const T* { return ptr_ + size_; }
  constexpr auto size() const noexcept -> size_t { return size_; }
  constexpr auto capacity() const noexcept -> size_t { return capacity_; }
  constexpr auto data() noexcept -> T* { return ptr_; }
  constexpr auto data() const noexcept -> const T* { return ptr_; }
  constexpr void clear() { size_ = 0; }
  constexpr void try_resize(size_t count) {
    try_reserve(count);
    size_ = min_of(count, capacity_);
  }
  constexpr void try_reserve(size_t new_capacity) {
    if (new_capacity > capacity_) grow_(*this, new_capacity);
  }
  constexpr void push_back(const T& value) {
    try_reserve(size_ + 1);
    ptr_[size_++] = value;
  }
  template <typename U>
  constexpr
      void
      append(const U* begin, const U* end) {
    while (begin != end) {
      auto count = to_unsigned(end - begin);
      try_reserve(size_ + count);
      auto free_cap = capacity_ - size_;
      if (free_cap < count) count = free_cap;
      T* out = ptr_ + size_;
      for (size_t i = 0; i < count; ++i) out[i] = begin[i];
      size_ += count;
      begin += count;
    }
  }
  template <typename Idx> constexpr auto operator[](Idx index) -> T& {
    return ptr_[index];
  }
  template <typename Idx>
  constexpr auto operator[](Idx index) const -> const T& {
    return ptr_[index];
  }
};
struct buffer_traits {
  constexpr explicit buffer_traits(size_t) {}
  constexpr auto count() const -> size_t { return 0; }
  constexpr auto limit(size_t size) const -> size_t { return size; }
};
template <typename OutputIt, typename T, typename Traits = buffer_traits>
class iterator_buffer : public Traits, public buffer<T> {
 private:
  auto out() -> T* { return &*this->end(); }
};
template <typename Container>
class container_buffer : public buffer<typename Container::value_type> {
 private:
};
template <typename T = char> class counting_buffer : public buffer<T> {
 private:
  enum { buffer_size = 256 };
  T data_[buffer_size];
  size_t count_ = 0;
  static constexpr void grow(buffer<T>& buf, size_t) {
    if (buf.size() != buffer_size) return;
    static_cast<counting_buffer&>(buf).count_ += buf.size();
    buf.clear();
  }
 public:
  constexpr counting_buffer() : buffer<T>(grow, data_, 0, buffer_size) {}
  constexpr auto count() const noexcept -> size_t {
    return count_ + this->size();
  }
};
template <typename T>
struct is_back_insert_iterator<basic_appender<T>> : std::true_type {};
template <typename OutputIt, typename InputIt, typename = void>
struct has_back_insert_iterator_container_append : std::false_type {};
template <typename OutputIt, typename InputIt>
struct has_back_insert_iterator_container_append<
    OutputIt, InputIt,
    void_t<decltype(get_container(std::declval<OutputIt>())
                        .append(std::declval<InputIt>(),
                                std::declval<InputIt>()))>> : std::true_type {};
template <typename T, typename InputIt, typename OutputIt,
          fmt::enable_if_t<(is_back_insert_iterator<OutputIt>::value&& has_back_insert_iterator_container_append< OutputIt, InputIt>::value), int> = 0>
constexpr auto copy(InputIt begin, InputIt end, OutputIt out)
    -> OutputIt {
  get_container(out).append(begin, end);
  return out;
}
template <typename T, typename InputIt, typename OutputIt,
          fmt::enable_if_t<(is_back_insert_iterator<OutputIt>::value && !has_back_insert_iterator_container_append< OutputIt, InputIt>::value), int> = 0>
constexpr auto copy(InputIt begin, InputIt end, OutputIt out)
    -> OutputIt {
  auto& c = get_container(out);
  c.insert(c.end(), begin, end);
  return out;
}
template <typename T, typename InputIt, typename OutputIt,
          fmt::enable_if_t<(!is_back_insert_iterator<OutputIt>::value), int> = 0>
constexpr auto copy(InputIt begin, InputIt end, OutputIt out) -> OutputIt {
  while (begin != end) *out++ = static_cast<T>(*begin++);
  return out;
}
template <typename T, typename V, typename OutputIt>
auto get_buffer(OutputIt out) -> buffer<T>& {
  return get_container(out);
}
template <typename Buf, typename OutputIt>
auto get_iterator(Buf& buf, OutputIt) -> decltype(buf.out()) {
  return buf.out();
}
template <typename T, typename OutputIt>
auto get_iterator(buffer<T>&, OutputIt out) -> OutputIt {
  return out;
}
template <typename T, typename Char> struct type_is_unformattable_for;
template <typename Char> struct string_value {
  const Char* data;
  size_t size;
  auto str() const -> basic_string_view<Char> { return {data, size}; }
};
template <typename Context> struct custom_value {
  using char_type = typename Context::char_type;
  void* value;
  void (*format)(void* arg, parse_context<char_type>& parse_ctx, Context& ctx);
};
template <typename Char> struct named_arg_value {
  const named_arg_info<Char>* data;
  size_t size;
};
struct custom_tag {};
template <typename Context> class value {
 public:
  using char_type = typename Context::char_type;
  union {
    monostate no_value;
    int int_value;
    unsigned uint_value;
    long long long_long_value;
    unsigned long long ulong_long_value;
    int128_opt int128_value;
    uint128_opt uint128_value;
    bool bool_value;
    char_type char_value;
    float float_value;
    double double_value;
    long double long_double_value;
    const void* pointer;
    string_value<char_type> string;
    custom_value<Context> custom;
    named_arg_value<char_type> named_args;
  };
  constexpr inline __attribute__((always_inline)) value() : no_value() {}
  constexpr inline __attribute__((always_inline)) value(signed char x) : int_value(x) {}
  constexpr inline __attribute__((always_inline)) value(unsigned char x ) : uint_value(x) {}
  constexpr inline __attribute__((always_inline)) value(signed short x) : int_value(x) {}
  constexpr inline __attribute__((always_inline)) value(unsigned short x ) : uint_value(x) {}
  constexpr inline __attribute__((always_inline)) value(int x) : int_value(x) {}
  constexpr inline __attribute__((always_inline)) value(unsigned x ) : uint_value(x) {}
  constexpr inline __attribute__((always_inline)) value(long x ) : value(long_type(x)) {}
  constexpr inline __attribute__((always_inline)) value(unsigned long x )
      : value(ulong_type(x)) {}
  constexpr inline __attribute__((always_inline)) value(long long x ) : long_long_value(x) {}
  constexpr inline __attribute__((always_inline)) value(unsigned long long x )
      : ulong_long_value(x) {}
  inline __attribute__((always_inline)) value(int128_opt x ) : int128_value(x) {}
  template <typename T, typename Formatter>
  static void format_custom(void* arg, parse_context<char_type>& parse_ctx,
                            Context& ctx) {
    auto f = Formatter();
    parse_ctx.advance_to(f.parse(parse_ctx));
    using qualified_type =
        conditional_t<has_formatter<const T, char_type>(), const T, T>;
    const auto& cf = f;
    ctx.advance_to(cf.format(*static_cast<qualified_type*>(arg), ctx));
  }
};
enum { packed_arg_bits = 4 };
enum { max_packed_args = 62 / packed_arg_bits };
enum : unsigned long long { is_unpacked_bit = 1ULL << 63 };
enum : unsigned long long { has_named_args_bit = 1ULL << 62 };
template <typename It, typename T, typename Enable = void>
struct is_output_iterator : std::false_type {};
template <> struct is_output_iterator<appender, char> : std::true_type {};
template <typename It, typename T>
struct is_output_iterator<
    It, T,
    enable_if_t<std::is_assignable<decltype(*std::declval<decay_t<It>&>()++),
                                   T>::value>> : std::true_type {};
class locale_ref {
 public:
  template <typename Locale> auto get() const -> Locale;
};
template <typename> constexpr auto encode_types() -> unsigned long long {
  return 0;
}
template <typename Context, typename Arg, typename... Args>
constexpr auto encode_types() -> unsigned long long {
  return static_cast<unsigned>(stored_type_constant<Arg, Context>::value) |
         (encode_types<Context, Args...>() << packed_arg_bits);
}
template <typename Context, typename... T, size_t NUM_ARGS = sizeof...(T)>
constexpr auto make_descriptor() -> unsigned long long {
  return NUM_ARGS <= max_packed_args ? encode_types<Context, T...>()
                                     : is_unpacked_bit | NUM_ARGS;
}
template <typename Context, int NUM_ARGS>
using arg_t = conditional_t<NUM_ARGS <= max_packed_args, value<Context>,
                            basic_format_arg<Context>>;
template <typename Context, int NUM_ARGS, int NUM_NAMED_ARGS,
          unsigned long long DESC>
struct named_arg_store {
  arg_t<Context, NUM_ARGS> args[1 + NUM_ARGS];
  named_arg_info<typename Context::char_type> named_args[NUM_NAMED_ARGS];
  template <typename... T>
  constexpr inline __attribute__((always_inline)) named_arg_store(T&... values)
      : args{{named_args, NUM_NAMED_ARGS}, values...} {
    int arg_index = 0, named_arg_index = 0;
    using unused = int[]; (void)unused { 0, (init_named_arg(named_args, arg_index, named_arg_index, values), 0)... };
  }
  named_arg_store(named_arg_store&& rhs) {
    args[0] = {named_args, NUM_NAMED_ARGS};
    for (size_t i = 1; i < sizeof(args) / sizeof(*args); ++i)
      args[i] = rhs.args[i];
    for (size_t i = 0; i < NUM_NAMED_ARGS; ++i)
      named_args[i] = rhs.named_args[i];
  }
  named_arg_store(const named_arg_store& rhs) = delete;
  named_arg_store& operator=(const named_arg_store& rhs) = delete;
  named_arg_store& operator=(named_arg_store&& rhs) = delete;
  operator const arg_t<Context, NUM_ARGS>*() const { return args + 1; }
};
template <typename Context, int NUM_ARGS, int NUM_NAMED_ARGS,
          unsigned long long DESC>
struct format_arg_store {
  using type =
      conditional_t<NUM_NAMED_ARGS == 0,
                    arg_t<Context, NUM_ARGS>[max_of(1, NUM_ARGS)],
                    named_arg_store<Context, NUM_ARGS, NUM_NAMED_ARGS, DESC>>;
  type args;
};
template <typename T, typename Char, type TYPE> struct native_formatter {
 private:
  dynamic_format_specs<Char> specs_;
 public:
  using nonlocking = void;
  constexpr auto parse(parse_context<Char>& ctx) -> const Char* {
    if (ctx.begin() == ctx.end() || *ctx.begin() == '}') return ctx.begin();
    auto end = parse_format_specs(ctx.begin(), ctx.end(), specs_, ctx, TYPE);
    if (const_check(TYPE == type::char_type)) check_char_specs(specs_);
    return end;
  }
  template <type U = TYPE,
            fmt::enable_if_t<(U == type::string_type || U == type::cstring_type || U == type::char_type), int> = 0>
  constexpr void set_debug_format(bool set = true) {
    specs_.set_type(set ? presentation_type::debug : presentation_type::none);
  }
#pragma clang diagnostic ignored "-Wundefined-inline"
  template <typename FormatContext>
  constexpr auto format(const T& val, FormatContext& ctx) const
      -> decltype(ctx.out());
};
template <typename T, typename Enable = void>
struct locking
    : bool_constant<mapped_type_constant<T>::value == type::custom_type> {};
template <typename T>
struct locking<T, void_t<typename formatter<remove_cvref_t<T>>::nonlocking>>
    : std::false_type {};
template <typename T = int> constexpr inline auto is_locking() -> bool {
  return locking<T>::value;
}
template <typename T1, typename T2, typename... Tail>
constexpr inline auto is_locking() -> bool {
  return locking<T1>::value || is_locking<T2, Tail...>();
}
        void vformat_to(buffer<char>& buf, string_view fmt, format_args args,
                        locale_ref loc = {});
        void vprint_mojibake(FILE*, string_view, format_args, bool);
}
template <typename Char>
constexpr void parse_context<Char>::do_check_arg_id(int arg_id) {
  if (detail::is_constant_evaluated() && use_constexpr_cast) {
    auto ctx = static_cast<detail::compile_parse_context<Char>*>(this);
    if (arg_id >= ctx->num_args()) report_error("argument not found");
  }
}
template <typename Char>
constexpr void parse_context<Char>::check_dynamic_spec(int arg_id) {
  using detail::compile_parse_context;
  if (detail::is_constant_evaluated() && use_constexpr_cast)
    static_cast<compile_parse_context<Char>*>(this)->check_dynamic_spec(arg_id);
}
template <typename T> class basic_appender {
 protected:
  detail::buffer<T>* container;
 public:
  using container_type = detail::buffer<T>;
  constexpr basic_appender(detail::buffer<T>& buf) : container(&buf) {}
  constexpr auto operator=(T c) -> basic_appender& {
    container->push_back(c);
    return *this;
  }
  constexpr auto operator*() -> basic_appender& { return *this; }
  constexpr auto operator++() -> basic_appender& { return *this; }
  constexpr auto operator++(int) -> basic_appender { return *this; }
};
template <typename Context> class basic_format_args {
 private:
  unsigned long long desc_;
  union {
    const detail::value<Context>* values_;
    const basic_format_arg<Context>* args_;
  };
  constexpr auto is_packed() const -> bool {
    return (desc_ & detail::is_unpacked_bit) == 0;
  }
  constexpr auto has_named_args() const -> bool {
    return (desc_ & detail::has_named_args_bit) != 0;
  }
  constexpr auto type(int index) const -> detail::type {
    int shift = index * detail::packed_arg_bits;
    unsigned mask = (1 << detail::packed_arg_bits) - 1;
    return static_cast<detail::type>((desc_ >> shift) & mask);
  }
  template <int NUM_ARGS, int NUM_NAMED_ARGS, unsigned long long DESC>
  using store =
      detail::format_arg_store<Context, NUM_ARGS, NUM_NAMED_ARGS, DESC>;
 public:
  using format_arg = basic_format_arg<Context>;
  constexpr basic_format_args() : desc_(0), args_(nullptr) {}
  template <int NUM_ARGS, int NUM_NAMED_ARGS, unsigned long long DESC,
            fmt::enable_if_t<(NUM_ARGS <= detail::max_packed_args), int> = 0>
  constexpr inline __attribute__((always_inline)) basic_format_args(
      const store<NUM_ARGS, NUM_NAMED_ARGS, DESC>& s)
      : desc_(DESC | (NUM_NAMED_ARGS != 0 ? +detail::has_named_args_bit : 0)),
        values_(s.args) {}
  template <int NUM_ARGS, int NUM_NAMED_ARGS, unsigned long long DESC,
            fmt::enable_if_t<(NUM_ARGS > detail::max_packed_args), int> = 0>
  constexpr basic_format_args(const store<NUM_ARGS, NUM_NAMED_ARGS, DESC>& s)
      : desc_(DESC | (NUM_NAMED_ARGS != 0 ? +detail::has_named_args_bit : 0)),
        args_(s.args) {}
  constexpr basic_format_args(const format_arg* args, int count,
                              bool has_named = false)
      : desc_(detail::is_unpacked_bit | detail::to_unsigned(count) |
              (has_named ? +detail::has_named_args_bit : 0)),
        args_(args) {}
  constexpr auto get(int id) const -> format_arg {
    return -1;
  }
  auto max_size() const -> int {
    unsigned long long max_packed = detail::max_packed_args;
    return static_cast<int>(is_packed() ? max_packed
                                        : desc_ & ~detail::is_unpacked_bit);
  }
};
template <typename Char = char> struct runtime_format_string {
  basic_string_view<Char> str;
};
inline auto runtime(string_view s) -> runtime_format_string<> { return {{s}}; }
template <typename... T> struct fstring {
 private:
  static constexpr int num_static_named_args =
      detail::count_static_named_args<T...>();
  using checker = detail::format_string_checker<
      char, static_cast<int>(sizeof...(T)), num_static_named_args,
      num_static_named_args != detail::count_named_args<T...>()>;
  using arg_pack = detail::arg_pack<T...>;
 public:
  string_view str;
  using t = fstring;
};
template <typename... T> using format_string = typename fstring<T...>::t;
template <typename T, typename Char = char>
using is_formattable = bool_constant<!std::is_same<
    detail::mapped_t<conditional_t<std::is_void<T>::value, int*, T>, Char>,
    void>::value>;
template <typename T, typename Char = char>
concept formattable = is_formattable<remove_reference_t<T>, Char>::value;
template <typename T, typename Char>
using has_formatter [[deprecated]] = std::is_constructible<formatter<T, Char>>;
template <typename T, typename Char>
struct formatter<T, Char,
                 enable_if_t<detail::type_constant<T, Char>::value !=
                             detail::type::custom_type>>
    : detail::native_formatter<T, Char, detail::type_constant<T, Char>::value> {
};
template <typename Context = context, typename... T,
          int NUM_ARGS = sizeof...(T),
          int NUM_NAMED_ARGS = detail::count_named_args<T...>(),
          unsigned long long DESC = detail::make_descriptor<Context, T...>()>
constexpr inline __attribute__((always_inline)) auto make_format_args(T&... args)
    -> detail::format_arg_store<Context, NUM_ARGS, NUM_NAMED_ARGS, DESC> {
  return {{args...}};
}
template <typename... T>
using vargs =
    detail::format_arg_store<context, sizeof...(T),
                             detail::count_named_args<T...>(),
                             detail::make_descriptor<context, T...>()>;
template <typename Char, typename T>
inline auto arg(const Char* name, const T& arg) -> detail::named_arg<Char, T> {
  return {name, arg};
}
template <typename OutputIt,
          fmt::enable_if_t<(detail::is_output_iterator<remove_cvref_t<OutputIt>, char>::value), int> = 0>
auto vformat_to(OutputIt&& out, string_view fmt, format_args args)
    -> remove_cvref_t<OutputIt> {
  auto&& buf = detail::get_buffer<char>(out);
  detail::vformat_to(buf, fmt, args, {});
  return detail::get_iterator(buf, out);
}
template <typename OutputIt, typename... T,
          fmt::enable_if_t<(detail::is_output_iterator<remove_cvref_t<OutputIt>, char>::value), int> = 0>
inline __attribute__((always_inline)) auto format_to(OutputIt&& out, format_string<T...> fmt, T&&... args)
    -> remove_cvref_t<OutputIt> {
  return vformat_to(out, fmt.str, vargs<T...>{{args...}});
}
#pragma clang diagnostic pop
};
}
namespace fmt { inline namespace v11 {
namespace detail {
template <typename Exception> inline void do_throw(const Exception& x) {
  volatile bool b = true;
  if (b) throw x;
}
}
} }
namespace fmt { inline namespace v11 {
template <typename Char, typename Traits, typename Allocator>
struct is_contiguous<std::basic_string<Char, Traits, Allocator>>
    : std::true_type {};
namespace detail {
inline auto clz(uint32_t x) -> int {
  ((x != 0) ? (void)0 : fmt::detail::assert_fail("format.h", 195, ("")));
#pragma warning(suppress: 6102)
  unsigned long r = 0;
  _BitScanReverse(&r, x);
  return 31 ^ static_cast<int>(r);
}
inline auto clzll(uint64_t x) -> int {
  ((x != 0) ? (void)0 : fmt::detail::assert_fail("format.h", 204, ("")));
#pragma warning(suppress: 6102)
  unsigned long r = 0;
  _BitScanReverse64(&r, x);
  return 63 ^ static_cast<int>(r);
}
constexpr inline void abort_fuzzing_if(bool condition) {
  ignore_unused(condition);
}
template <typename Char> using std_string_view = std::basic_string_view<Char>;
template <typename Char, Char... C> struct string_literal {
  static constexpr Char value[sizeof...(C)] = {C...};
  constexpr operator basic_string_view<Char>() const {
    return {value, sizeof...(C)};
  }
};
template <typename To, typename From, fmt::enable_if_t<(sizeof(To) == sizeof(From)), int> = 0>
constexpr auto bit_cast(const From& from) -> To {
  if (is_constant_evaluated()) return std::bit_cast<To>(from);
  auto to = To();
  std::memcpy(static_cast<void*>(&to), &from, sizeof(to));
  return to;
}
inline auto is_big_endian() -> bool {
  return false;
}
class uint128_fallback {
 private:
  uint64_t lo_, hi_;
 public:
  constexpr uint128_fallback(uint64_t hi, uint64_t lo) : lo_(lo), hi_(hi) {}
  constexpr uint128_fallback(uint64_t value = 0) : lo_(value), hi_(0) {}
  constexpr auto high() const noexcept -> uint64_t { return hi_; }
  constexpr auto low() const noexcept -> uint64_t { return lo_; }
  template <typename T, fmt::enable_if_t<(std::is_integral<T>::value), int> = 0>
  constexpr explicit operator T() const {
    return static_cast<T>(lo_);
  }
  friend constexpr auto operator==(const uint128_fallback& lhs,
                                   const uint128_fallback& rhs) -> bool {
    return lhs.hi_ == rhs.hi_ && lhs.lo_ == rhs.lo_;
  }
  friend constexpr auto operator!=(const uint128_fallback& lhs,
                                   const uint128_fallback& rhs) -> bool {
    return !(lhs == rhs);
  }
  friend constexpr auto operator>(const uint128_fallback& lhs,
                                  const uint128_fallback& rhs) -> bool {
    return lhs.hi_ != rhs.hi_ ? lhs.hi_ > rhs.hi_ : lhs.lo_ > rhs.lo_;
  }
  friend constexpr auto operator|(const uint128_fallback& lhs,
                                  const uint128_fallback& rhs)
      -> uint128_fallback {
    return {lhs.hi_ | rhs.hi_, lhs.lo_ | rhs.lo_};
  }
  friend constexpr auto operator&(const uint128_fallback& lhs,
                                  const uint128_fallback& rhs)
      -> uint128_fallback {
    return {lhs.hi_ & rhs.hi_, lhs.lo_ & rhs.lo_};
  }
  friend constexpr auto operator~(const uint128_fallback& n)
      -> uint128_fallback {
    return {~n.hi_, ~n.lo_};
  }
  friend constexpr auto operator+(const uint128_fallback& lhs,
                                      const uint128_fallback& rhs)
      -> uint128_fallback {
    auto result = uint128_fallback(lhs);
    result += rhs;
    return result;
  }
  friend constexpr auto operator*(const uint128_fallback& lhs, uint32_t rhs)
      -> uint128_fallback {
    ((lhs.hi_ == 0) ? (void)0 : fmt::detail::assert_fail("format.h", 325, ("")));
    uint64_t hi = (lhs.lo_ >> 32) * rhs;
    uint64_t lo = (lhs.lo_ & ~uint32_t()) * rhs;
    uint64_t new_lo = (hi << 32) + lo;
    return {(hi >> 32) + (new_lo < lo ? 1 : 0), new_lo};
  }
  friend constexpr auto operator-(const uint128_fallback& lhs, uint64_t rhs)
      -> uint128_fallback {
    return {lhs.hi_ - (lhs.lo_ < rhs ? 1 : 0), lhs.lo_ - rhs};
  }
  constexpr auto operator>>(int shift) const -> uint128_fallback {
    if (shift == 64) return {0, hi_};
    if (shift > 64) return uint128_fallback(0, hi_) >> (shift - 64);
    return {hi_ >> shift, (hi_ << (64 - shift)) | (lo_ >> shift)};
  }
  constexpr auto operator<<(int shift) const -> uint128_fallback {
    if (shift == 64) return {lo_, 0};
    if (shift > 64) return uint128_fallback(lo_, 0) << (shift - 64);
    return {hi_ << shift | (lo_ >> (64 - shift)), (lo_ << shift)};
  }
  constexpr auto operator>>=(int shift) -> uint128_fallback& {
    return *this = *this >> shift;
  }
  constexpr void operator+=(uint128_fallback n) {
    uint64_t new_lo = lo_ + n.lo_;
    uint64_t new_hi = hi_ + n.hi_ + (new_lo < lo_ ? 1 : 0);
    ((new_hi >= hi_) ? (void)0 : fmt::detail::assert_fail("format.h", 351, ("")));
    lo_ = new_lo;
    hi_ = new_hi;
  }
  constexpr void operator&=(uint128_fallback n) {
    lo_ &= n.lo_;
    hi_ &= n.hi_;
  }
};
using uint128_t = conditional_t<0, uint128_opt, uint128_fallback>;
using uintptr_t = ::uintptr_t;
template <typename T> constexpr auto max_value() -> T {
  return (std::numeric_limits<T>::max)();
}
template <typename T> constexpr auto num_bits() -> int {
  return std::numeric_limits<T>::digits;
}
template <> constexpr auto num_bits<int128_opt>() -> int { return 128; }
template <> constexpr auto num_bits<uint128_opt>() -> int { return 128; }
template <> constexpr auto num_bits<uint128_fallback>() -> int { return 128; }
template <typename UInt>
constexpr inline auto countl_zero_fallback(UInt n) -> int {
  int lz = 0;
  constexpr UInt msb_mask = static_cast<UInt>(1) << (num_bits<UInt>() - 1);
  for (; (n & msb_mask) == 0; n <<= 1) lz++;
  return lz;
}
constexpr inline auto countl_zero(uint32_t n) -> int {
  if (!is_constant_evaluated()) return detail::clz(n);
  return countl_zero_fallback(n);
}
constexpr inline auto countl_zero(uint64_t n) -> int {
  if (!is_constant_evaluated()) return detail::clzll(n);
  return countl_zero_fallback(n);
}
inline __attribute__((always_inline)) void assume(bool condition) {
  (void)condition;
  __builtin_assume(condition);
}
template <typename OutputIt,
          fmt::enable_if_t<(is_back_insert_iterator<OutputIt>::value&& is_contiguous<typename OutputIt::container>::value), int> = 0>
__attribute__((no_sanitize("undefined")))
using reserve_iterator =
    remove_reference_t<decltype(reserve(std::declval<OutputIt&>(), 0))>;
template <typename T, typename OutputIt>
constexpr auto to_pointer(OutputIt, size_t) -> T* {
  return nullptr;
}
template <typename T>
constexpr auto to_pointer(basic_appender<T> it, size_t n) -> T* {
  buffer<T>& buf = get_container(it);
  buf.try_reserve(buf.size() + n);
  auto size = buf.size();
  if (buf.capacity() < size + n) return nullptr;
  buf.try_resize(size + n);
  return buf.data() + size;
}
template <typename OutputIt,
          fmt::enable_if_t<(is_back_insert_iterator<OutputIt>::value&& is_contiguous<typename OutputIt::container>::value), int> = 0>
inline auto base_iterator(OutputIt it,
                          typename OutputIt::container_type::value_type*)
    -> OutputIt {
  return it;
}
template <typename Iterator>
constexpr auto base_iterator(Iterator, Iterator it) -> Iterator {
  return it;
}
template <typename OutputIt, typename Size, typename T>
constexpr auto fill_n(OutputIt out, Size count, const T& value)
    -> OutputIt {
  for (Size i = 0; i < count; ++i) *out++ = value;
  return out;
}
template <typename T, typename Size>
constexpr auto fill_n(T* out, Size count, char value) -> T* {
  if (is_constant_evaluated()) return fill_n<T*, Size, T>(out, count, value);
  std::memset(out, value, to_unsigned(count));
  return out + count;
}
template <typename OutChar, typename InputIt, typename OutputIt>
constexpr __attribute__((noinline)) auto copy_noinline(InputIt begin, InputIt end,
                                              OutputIt out) -> OutputIt {
  return copy<OutChar>(begin, end, out);
}
constexpr inline uint32_t invalid_code_point = ~uint32_t();
template <typename T> struct is_integral : std::is_integral<T> {};
template <> struct is_integral<int128_opt> : std::true_type {};
template <> struct is_integral<uint128_t> : std::true_type {};
template <typename T>
using is_signed =
    std::integral_constant<bool, std::numeric_limits<T>::is_signed ||
                                     std::is_same<T, int128_opt>::value>;
template <typename T>
using is_integer =
    bool_constant<is_integral<T>::value && !std::is_same<T, bool>::value &&
                  !std::is_same<T, char>::value &&
                  !std::is_same<T, wchar_t>::value>;
struct float128 {};
template <typename T> using is_float128 = std::is_same<T, float128>;
template <typename T> struct is_floating_point : std::is_floating_point<T> {};
template <> struct is_floating_point<float128> : std::true_type {};
template <typename T, bool = is_floating_point<T>::value>
struct is_fast_float : bool_constant<std::numeric_limits<T>::is_iec559 &&
                                     sizeof(T) <= sizeof(double)> {};
template <typename T> struct is_fast_float<T, false> : std::false_type {};
template <typename T>
using is_double_double = bool_constant<std::numeric_limits<T>::digits == 106>;
template <typename T> struct allocator {
  using value_type = T;
  T* allocate(size_t n) {
    ((n <= max_value<size_t>() / sizeof(T)) ? (void)0 : fmt::detail::assert_fail("format.h", 746, ("")));
    T* p = static_cast<T*>(malloc(n * sizeof(T)));
    if (!p) detail::do_throw(std::bad_alloc());
    return p;
  }
  void deallocate(T* p, size_t) { free(p); }
};
}
enum { inline_buffer_size = 500 };
template <typename T, size_t SIZE = inline_buffer_size,
          typename Allocator = detail::allocator<T>>
class basic_memory_buffer : public detail::buffer<T> {
 private:
  T store_[SIZE];
                        Allocator alloc_;
  constexpr void deallocate() {
    T* data = this->data();
    if (data != store_) alloc_.deallocate(data, this->capacity());
  }
  static constexpr void grow(detail::buffer<T>& buf, size_t size) {
    detail::abort_fuzzing_if(size > 5000);
    auto& self = static_cast<basic_memory_buffer&>(buf);
    const size_t max_size =
        std::allocator_traits<Allocator>::max_size(self.alloc_);
    size_t old_capacity = buf.capacity();
    size_t new_capacity = old_capacity + old_capacity / 2;
    if (size > new_capacity)
      new_capacity = size;
    else if (new_capacity > max_size)
      new_capacity = max_of(size, max_size);
    T* old_data = buf.data();
    T* new_data = self.alloc_.allocate(new_capacity);
    detail::assume(buf.size() <= new_capacity);
    memcpy(new_data, old_data, buf.size() * sizeof(T));
    self.set(new_data, new_capacity);
    if (old_data != self.store_) self.alloc_.deallocate(old_data, old_capacity);
  }
 public:
  using value_type = T;
  using const_reference = const T&;
  constexpr explicit basic_memory_buffer(
      const Allocator& alloc = Allocator())
      : detail::buffer<T>(grow), alloc_(alloc) {
    this->set(store_, SIZE);
    if (detail::is_constant_evaluated()) detail::fill_n(store_, SIZE, T());
  }
  constexpr ~basic_memory_buffer() { deallocate(); }
 public:
  constexpr basic_memory_buffer(basic_memory_buffer&& other) noexcept
      : detail::buffer<T>(grow) {
    move(other);
  }
  auto operator=(basic_memory_buffer&& other) noexcept -> basic_memory_buffer& {
    ((this != &other) ? (void)0 : fmt::detail::assert_fail("format.h", 856, ("")));
    deallocate();
    move(other);
    return *this;
  }
  auto get_allocator() const -> Allocator { return alloc_; }
  constexpr void resize(size_t count) { this->try_resize(count); }
  void reserve(size_t new_capacity) { this->try_reserve(new_capacity); }
  using detail::buffer<T>::append;
  template <typename ContiguousRange>
  constexpr void append(const ContiguousRange& range) {
    append(range.data(), range.data() + range.size());
  }
};
using memory_buffer = basic_memory_buffer<char>;
template <size_t SIZE>
[[nodiscard]] auto to_string(const basic_memory_buffer<char, SIZE>& buf)
    -> std::string {
  auto size = buf.size();
  detail::assume(size < std::string().max_size());
};
#pragma clang diagnostic ignored "-Wweak-vtables"
class format_error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};
class loc_value;
namespace detail {
        auto write_console(int fd, string_view text) -> bool;
template <typename T, fmt::enable_if_t<(is_signed<T>::value), int> = 0>
constexpr auto is_negative(T value) -> bool {
  return value < 0;
}
template <typename T, fmt::enable_if_t<(!is_signed<T>::value), int> = 0>
constexpr auto is_negative(T) -> bool {
  return false;
}
template <typename T>
using uint32_or_64_or_128_t =
    conditional_t<num_bits<T>() <= 32 && !0,
                  uint32_t,
                  conditional_t<num_bits<T>() <= 64, uint64_t, uint128_t>>;
template <typename T>
using uint64_or_128_t = conditional_t<num_bits<T>() <= 64, uint64_t, uint128_t>;
inline auto digits2(size_t value) -> const char* {
  alignas(2) static const char data[] =
      "0001020304050607080910111213141516171819"
      "2021222324252627282930313233343536373839"
      "4041424344454647484950515253545556575859"
      "6061626364656667686970717273747576777879"
      "8081828384858687888990919293949596979899";
  return &data[value * 2];
}
template <typename Char> constexpr auto getsign(sign s) -> Char {
  return static_cast<char>(((' ' << 24) | ('+' << 16) | ('-' << 8)) >>
                           (static_cast<int>(s) * 8));
}
template <typename T> constexpr auto count_digits_fallback(T n) -> int {
  int count = 1;
  for (;;) {
    if (n < 10) return count;
    if (n < 100) return count + 1;
    if (n < 1000) return count + 2;
    if (n < 10000) return count + 3;
    n /= 10000u;
    count += 4;
  }
}
inline auto do_count_digits(uint64_t n) -> int {
  static constexpr uint8_t bsr2log10[] = {
      1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5,
      6, 6, 6, 7, 7, 7, 7, 8, 8, 8, 9, 9, 9, 10, 10, 10,
      10, 11, 11, 11, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 15, 15,
      15, 16, 16, 16, 16, 17, 17, 17, 18, 18, 18, 19, 19, 19, 19, 20};
  auto t = bsr2log10[detail::clzll(n | 1) ^ 63];
  static constexpr const uint64_t zero_or_powers_of_10[] = {
      0, 0, 1U * 10, (1U) * 100, (1U) * 1000, (1U) * 10000, (1U) * 100000, (1U) * 1000000, (1U) * 10000000, (1U) * 100000000, (1U) * 1000000000, 1000000000ULL * 10, (1000000000ULL) * 100, (1000000000ULL) * 1000, (1000000000ULL) * 10000, (1000000000ULL) * 100000, (1000000000ULL) * 1000000, (1000000000ULL) * 10000000, (1000000000ULL) * 100000000, (1000000000ULL) * 1000000000,
      10000000000000000000ULL};
  return t - (n < zero_or_powers_of_10[t]);
}
constexpr inline auto count_digits(uint64_t n) -> int {
  if (!is_constant_evaluated() && !2) return do_count_digits(n);
  return count_digits_fallback(n);
}
constexpr inline auto count_digits(uint32_t n) -> int {
  if (!is_constant_evaluated() && !2) return do_count_digits(n);
  return count_digits_fallback(n);
}
template <typename Int> constexpr auto digits10() noexcept -> int {
  return std::numeric_limits<Int>::digits10;
}
template <typename Char>
constexpr inline __attribute__((always_inline)) void write2digits(Char* out, size_t value) {
  if (!is_constant_evaluated() && std::is_same<Char, char>::value &&
      !2) {
    memcpy(out, digits2(value), 2);
    return;
  }
  *out++ = static_cast<Char>('0' + value / 10);
  *out = static_cast<Char>('0' + value % 10);
};
enum class to_utf8_error_policy { abort, replace };
inline auto umul128(uint64_t x, uint64_t y) noexcept -> uint128_fallback {
  auto hi = uint64_t();
  auto lo = _umul128(x, y, &hi);
  return {hi, lo};
}
namespace dragonbox {
inline auto floor_log10_pow2(int e) noexcept -> int {
  ((e <= 2620 && e >= -2620) ? (void)0 : fmt::detail::assert_fail("format.h", 1378, ("too large exponent")));
  static_assert((-1 >> 1) == -1, "right shift is not arithmetic");
  return (e * 315653) >> 20;
}
inline auto floor_log2_pow10(int e) noexcept -> int {
  ((e <= 1233 && e >= -1233) ? (void)0 : fmt::detail::assert_fail("format.h", 1384, ("too large exponent")));
  return (e * 1741647) >> 19;
}
inline auto umul128_upper64(uint64_t x, uint64_t y) noexcept -> uint64_t {
  return __umulh(x, y);
}
inline auto umul192_upper128(uint64_t x, uint128_fallback y) noexcept
    -> uint128_fallback {
  uint128_fallback r = umul128(x, y.high());
  r += umul128_upper64(x, y.low());
  return r;
}
        auto get_cached_power(int k) noexcept -> uint128_fallback;
template <typename T, typename Enable = void> struct float_info;
template <typename T>
struct float_info<T, enable_if_t<std::numeric_limits<T>::digits == 64 ||
                                 std::numeric_limits<T>::digits == 113 ||
                                 is_float128<T>::value>> {
  using carrier_uint = detail::uint128_t;
  static const int exponent_bits = 15;
};
template <typename T>
struct float_info<T, enable_if_t<is_double_double<T>::value>> {
  using carrier_uint = detail::uint128_t;
};
template <typename T> struct decimal_fp {
  using significand_type = typename float_info<T>::carrier_uint;
  significand_type significand;
  int exponent;
};
template <typename T> auto to_decimal(T x) noexcept -> decimal_fp<T>;
}
template <typename Float> constexpr auto has_implicit_bit() -> bool {
  return std::numeric_limits<Float>::digits != 64;
}
template <typename Float> constexpr auto num_significand_bits() -> int {
  return is_float128<Float>() ? 112
                              : (std::numeric_limits<Float>::digits -
                                 (has_implicit_bit<Float>() ? 1 : 0));
}
template <typename Float>
constexpr auto exponent_mask() ->
    typename dragonbox::float_info<Float>::carrier_uint {
  using float_uint = typename dragonbox::float_info<Float>::carrier_uint;
  return ((float_uint(1) << dragonbox::float_info<Float>::exponent_bits) - 1)
         << num_significand_bits<Float>();
}
template <typename Float> constexpr auto exponent_bias() -> int {
  return is_float128<Float>() ? 16383
                              : std::numeric_limits<Float>::max_exponent - 1;
}
template <typename F> struct basic_fp {
  F f;
  int e;
  static constexpr const int num_significand_bits =
      static_cast<int>(sizeof(F) * num_bits<unsigned char>());
  constexpr basic_fp() : f(0), e(0) {}
  constexpr basic_fp(uint64_t f_val, int e_val) : f(f_val), e(e_val) {}
  template <typename Float> constexpr basic_fp(Float n) { assign(n); }
  template <typename Float, fmt::enable_if_t<(is_double_double<Float>::value), int> = 0>
  constexpr auto assign(Float n) -> bool {
    static_assert(std::numeric_limits<double>::is_iec559, "unsupported FP");
    return assign(static_cast<double>(n));
  }
};
using fp = basic_fp<unsigned long long>;
template <int SHIFT = 0, typename F>
constexpr auto normalize(basic_fp<F> value) -> basic_fp<F> {
  const auto implicit_bit = F(1) << num_significand_bits<double>();
}
class bigint {
 private:
  using bigit = uint32_t;
  using double_bigit = uint64_t;
  enum { bigit_bits = num_bits<bigit>() };
  enum { bigits_capacity = 32 };
  basic_memory_buffer<bigit, bigits_capacity> bigits_;
  int exp_;
  friend struct formatter<bigint>;
  constexpr auto get_bigit(int i) const -> bigit {
    return i >= exp_ && i < num_bigits() ? bigits_[i - exp_] : 0;
  }
  constexpr void subtract_bigits(int index, bigit other, bigit& borrow) {
    auto result = double_bigit(bigits_[index]) - other - borrow;
    bigits_[index] = static_cast<bigit>(result);
    borrow = static_cast<bigit>(result >> (bigit_bits * 2 - 1));
  }
  constexpr void remove_leading_zeros() {
    int num_bigits = static_cast<int>(bigits_.size()) - 1;
    while (num_bigits > 0 && bigits_[num_bigits] == 0) --num_bigits;
    bigits_.resize(to_unsigned(num_bigits + 1));
  }
  constexpr void subtract_aligned(const bigint& other) {
    ((other.exp_ >= exp_) ? (void)0 : fmt::detail::assert_fail("format.h", 2541, ("unaligned bigints")));
    ((compare(*this, other) >= 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2542, ("")));
    bigit borrow = 0;
    int i = other.exp_ - exp_;
    for (size_t j = 0, n = other.bigits_.size(); j != n; ++i, ++j)
      subtract_bigits(i, other.bigits_[j], borrow);
    if (borrow != 0) subtract_bigits(i, 0, borrow);
    ((borrow == 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2548, ("")));
    remove_leading_zeros();
  }
  constexpr void multiply(uint32_t value) {
    bigit carry = 0;
    const double_bigit wide_value = value;
    for (size_t i = 0, n = bigits_.size(); i < n; ++i) {
      double_bigit result = bigits_[i] * wide_value + carry;
      bigits_[i] = static_cast<bigit>(result);
      carry = static_cast<bigit>(result >> bigit_bits);
    }
    if (carry != 0) bigits_.push_back(carry);
  }
  template <typename UInt, fmt::enable_if_t<(std::is_same<UInt, uint64_t>::value || std::is_same<UInt, uint128_t>::value), int> = 0>
  constexpr void multiply(UInt value) {
    using half_uint =
        conditional_t<std::is_same<UInt, uint128_t>::value, uint64_t, uint32_t>;
    const int shift = num_bits<half_uint>() - bigit_bits;
    const UInt lower = static_cast<half_uint>(value);
    const UInt upper = value >> num_bits<half_uint>();
    UInt carry = 0;
    for (size_t i = 0, n = bigits_.size(); i < n; ++i) {
      UInt result = lower * bigits_[i] + static_cast<bigit>(carry);
      carry = (upper * bigits_[i] << shift) + (result >> bigit_bits) +
              (carry >> bigit_bits);
      bigits_[i] = static_cast<bigit>(result);
    }
    while (carry != 0) {
      bigits_.push_back(static_cast<bigit>(carry));
      carry >>= bigit_bits;
    }
  }
  template <typename UInt, fmt::enable_if_t<(std::is_same<UInt, uint64_t>::value || std::is_same<UInt, uint128_t>::value), int> = 0>
  constexpr void assign(UInt n) {
    size_t num_bigits = 0;
    do {
      bigits_[num_bigits++] = static_cast<bigit>(n);
      n >>= bigit_bits;
    } while (n != 0);
    bigits_.resize(num_bigits);
    exp_ = 0;
  }
 public:
  constexpr bigint() : exp_(0) {}
  explicit bigint(uint64_t n) { assign(n); }
  bigint(const bigint&) = delete;
  void operator=(const bigint&) = delete;
  constexpr void assign(const bigint& other) {
    auto size = other.bigits_.size();
    bigits_.resize(size);
    auto data = other.bigits_.data();
    copy<bigit>(data, data + size, bigits_.data());
    exp_ = other.exp_;
  }
  template <typename Int> constexpr void operator=(Int n) {
    ((n > 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2612, ("")));
    assign(uint64_or_128_t<Int>(n));
  }
  constexpr auto num_bigits() const -> int {
    return static_cast<int>(bigits_.size()) + exp_;
  }
  constexpr auto operator<<=(int shift) -> bigint& {
    ((shift >= 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2621, ("")));
    exp_ += shift / bigit_bits;
    shift %= bigit_bits;
    if (shift == 0) return *this;
    bigit carry = 0;
    for (size_t i = 0, n = bigits_.size(); i < n; ++i) {
      bigit c = bigits_[i] >> (bigit_bits - shift);
      bigits_[i] = (bigits_[i] << shift) + carry;
      carry = c;
    }
    if (carry != 0) bigits_.push_back(carry);
    return *this;
  }
  template <typename Int> constexpr auto operator*=(Int value) -> bigint& {
    ((value > 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2636, ("")));
    multiply(uint32_or_64_or_128_t<Int>(value));
    return *this;
  }
  friend constexpr auto compare(const bigint& b1, const bigint& b2) -> int {
    int num_bigits1 = b1.num_bigits(), num_bigits2 = b2.num_bigits();
    if (num_bigits1 != num_bigits2) return num_bigits1 > num_bigits2 ? 1 : -1;
    int i = static_cast<int>(b1.bigits_.size()) - 1;
    int j = static_cast<int>(b2.bigits_.size()) - 1;
    int end = i - j;
    if (end < 0) end = 0;
    for (; i >= end; --i, --j) {
      bigit b1_bigit = b1.bigits_[i], b2_bigit = b2.bigits_[j];
      if (b1_bigit != b2_bigit) return b1_bigit > b2_bigit ? 1 : -1;
    }
    if (i != j) return i > j ? 1 : -1;
    return 0;
  }
  friend constexpr auto add_compare(const bigint& lhs1, const bigint& lhs2,
                                        const bigint& rhs) -> int {
    int max_lhs_bigits = max_of(lhs1.num_bigits(), lhs2.num_bigits());
    int num_rhs_bigits = rhs.num_bigits();
    if (max_lhs_bigits + 1 < num_rhs_bigits) return -1;
    if (max_lhs_bigits > num_rhs_bigits) return 1;
    double_bigit borrow = 0;
    int min_exp = min_of(min_of(lhs1.exp_, lhs2.exp_), rhs.exp_);
    for (int i = num_rhs_bigits - 1; i >= min_exp; --i) {
      double_bigit sum = double_bigit(lhs1.get_bigit(i)) + lhs2.get_bigit(i);
      bigit rhs_bigit = rhs.get_bigit(i);
      if (sum > rhs_bigit + borrow) return 1;
      borrow = rhs_bigit + borrow - sum;
      if (borrow > 1) return -1;
      borrow <<= bigit_bits;
    }
    return borrow != 0 ? -1 : 0;
  }
  constexpr void assign_pow10(int exp) {
    ((exp >= 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2678, ("")));
    if (exp == 0) return *this = 1;
    int bitmask = 1 << (num_bits<unsigned>() -
                        countl_zero(static_cast<uint32_t>(exp)) - 1);
    *this = 5;
    bitmask >>= 1;
    while (bitmask != 0) {
      square();
      if ((exp & bitmask) != 0) *this *= 5;
      bitmask >>= 1;
    }
    *this <<= exp;
  }
  constexpr void square() {
    int num_bigits = static_cast<int>(bigits_.size());
  }
  constexpr void align(const bigint& other) {
    int exp_difference = exp_ - other.exp_;
    if (exp_difference <= 0) return;
    int num_bigits = static_cast<int>(bigits_.size());
    bigits_.resize(to_unsigned(num_bigits + exp_difference));
    for (int i = num_bigits - 1, j = i + exp_difference; i >= 0; --i, --j)
      bigits_[j] = bigits_[i];
    memset(bigits_.data(), 0, to_unsigned(exp_difference) * sizeof(bigit));
    exp_ -= exp_difference;
  }
  constexpr auto divmod_assign(const bigint& divisor) -> int {
    ((this != &divisor) ? (void)0 : fmt::detail::assert_fail("format.h", 2738, ("")));
    if (compare(*this, divisor) < 0) return 0;
    ((divisor.bigits_[divisor.bigits_.size() - 1u] != 0) ? (void)0 : fmt::detail::assert_fail("format.h", 2740, ("")));
    align(divisor);
    int quotient = 0;
    do {
      subtract_aligned(divisor);
      ++quotient;
    } while (compare(*this, divisor) >= 0);
    return quotient;
  }
};
enum dragon {
  predecessor_closer = 1,
  fixup = 2,
  fixed = 4,
};
constexpr inline void format_dragon(basic_fp<uint128_t> value,
                                          unsigned flags, int num_digits,
                                          buffer<char>& buf, int& exp10) {
  bigint numerator;
  bigint denominator;
  bigint lower;
  bigint upper_store;
  bigint* upper = nullptr;
  bool is_predecessor_closer = (flags & dragon::predecessor_closer) != 0;
  int shift = is_predecessor_closer ? 2 : 1;
  if (value.e >= 0) {
    numerator = value.f;
    numerator <<= value.e + shift;
    lower = 1;
    lower <<= value.e;
    if (is_predecessor_closer) {
      upper_store = 1;
      upper_store <<= value.e + 1;
      upper = &upper_store;
    }
    denominator.assign_pow10(exp10);
    denominator <<= shift;
  } else if (exp10 < 0) {
    numerator.assign_pow10(-exp10);
    lower.assign(numerator);
    if (is_predecessor_closer) {
      upper_store.assign(numerator);
      upper_store <<= 1;
      upper = &upper_store;
    }
    numerator *= value.f;
    numerator <<= shift;
    denominator = 1;
    denominator <<= shift - value.e;
  } else {
    numerator = value.f;
    numerator <<= shift;
    denominator.assign_pow10(exp10);
    denominator <<= shift - value.e;
    lower = 1;
    return;
  }
  buf.try_resize(to_unsigned(num_digits));
  for (int i = 0; i < num_digits - 1; ++i) {
    int digit = numerator.divmod_assign(denominator);
    buf[i] = static_cast<char>('0' + digit);
    numerator *= 10;
  }
  int digit = numerator.divmod_assign(denominator);
  auto result = add_compare(numerator, numerator, denominator);
  buf[num_digits - 1] = static_cast<char>('0' + digit);
}
template <typename Float, fmt::enable_if_t<(!is_double_double<Float>::value), int> = 0>
constexpr void format_hexfloat(Float value, format_specs specs,
                                     buffer<char>& buf) {
  static_assert(!std::is_same<Float, float>::value, "");
  using info = dragonbox::float_info<Float>;
  using carrier_uint = typename info::carrier_uint;
  const auto num_float_significand_bits = detail::num_significand_bits<Float>();
  basic_fp<carrier_uint> f(value);
  f.e += num_float_significand_bits;
  if (!has_implicit_bit<Float>()) --f.e;
  const auto num_fraction_bits =
      num_float_significand_bits + (has_implicit_bit<Float>() ? 1 : 0);
  const auto num_xdigits = (num_fraction_bits + 3) / 4;
  const auto leading_shift = ((num_xdigits - 1) * 4);
  const auto leading_mask = carrier_uint(0xF) << leading_shift;
  const auto leading_xdigit =
      static_cast<uint32_t>((f.f & leading_mask) >> leading_shift);
  if (leading_xdigit > 1) f.e -= (32 - countl_zero(leading_xdigit) - 1);
  int print_xdigits = num_xdigits - 1;
  if (specs.precision >= 0 && print_xdigits > specs.precision) {
    const int shift = ((print_xdigits - specs.precision - 1) * 4);
  }
  int exp = 0;
  bool use_dragon = true;
}
template <typename Char, typename OutputIt, typename T,
          fmt::enable_if_t<(std::is_same<T, void>::value), int> = 0>
auto write(OutputIt out, const T* value, const format_specs& specs = {},
           locale_ref = {}) -> OutputIt {
  return write_ptr<Char>(out, bit_cast<uintptr_t>(value), &specs);
}
template <typename Char, typename OutputIt, typename T,
          fmt::enable_if_t<(mapped_type_constant<T, Char>::value == type::custom_type && !std::is_fundamental<T>::value), int> = 0>
constexpr auto write(OutputIt out, const T& value) -> OutputIt {
};
using format_func = void (*)(detail::buffer<char>&, int, const char*);
        void do_report_error(format_func func, int error_code,
                             const char* message) noexcept;
        void format_error_code(buffer<char>& out, int error_code,
                               string_view message) noexcept;
template <typename T, typename Char, type TYPE>
template <typename FormatContext>
constexpr auto native_formatter<T, Char, TYPE>::format(
    const T& val, FormatContext& ctx) const -> decltype(ctx.out()) {
  if (!specs_.dynamic())
    return write<Char>(ctx.out(), val, specs_, ctx.locale());
  auto specs = format_specs(specs_);
  handle_dynamic_spec(specs.dynamic_width(), specs.width, specs_.width_ref,
                      ctx);
  handle_dynamic_spec(specs.dynamic_precision(), specs.precision,
                      specs_.precision_ref, ctx);
  return write<Char>(ctx.out(), val, specs, ctx.locale());
}
template <typename T, typename Enable = void>
struct is_locale : std::false_type {};
}
template <typename Locale, typename... T,
          fmt::enable_if_t<(detail::is_locale<Locale>::value), int> = 0>
[[nodiscard]] inline __attribute__((always_inline)) auto formatted_size(const Locale& loc,
                                             format_string<T...> fmt,
                                             T&&... args) -> size_t {
  auto buf = detail::counting_buffer<>();
  detail::vformat_to(buf, fmt.str, vargs<T...>{{args...}},
                     detail::locale_ref(loc));
  return buf.count();
}
        auto vformat(string_view fmt, format_args args) -> std::string;
template <typename... T>
[[nodiscard]] inline __attribute__((always_inline)) auto format(format_string<T...> fmt, T&&... args)
    -> std::string {
  return vformat(fmt.str, vargs<T...>{{args...}});
}
template <typename T, fmt::enable_if_t<(std::is_integral<T>::value), int> = 0>
[[nodiscard]] auto to_string(T value) -> std::string {
  char buffer[max_of(detail::digits10<T>() + 2, 5)];
  return {buffer, detail::write<char>(buffer, value)};
}
template <typename T, fmt::enable_if_t<(detail::use_format_as<T>::value), int> = 0>
[[nodiscard]] auto to_string(const T& value) -> std::string {
  return to_string(format_as(value));
}
template <typename T, fmt::enable_if_t<(!std::is_integral<T>::value && !detail::use_format_as<T>::value), int> = 0>
[[nodiscard]] auto to_string(const T& value) -> std::string {
  auto buffer = memory_buffer();
  detail::write<char>(appender(buffer), value);
  return {buffer.data(), buffer.size()};
}
} }
namespace spdlog {
class formatter;
namespace sinks {
class sink;
}
using filename_t = std::string;
using log_clock = std::chrono::system_clock;
using sink_ptr = std::shared_ptr<sinks::sink>;
using sinks_init_list = std::initializer_list<sink_ptr>;
using err_handler = std::function<void(const std::string &err_msg)>;
namespace fmt_lib = fmt;
using string_view_t = fmt::basic_string_view<char>;
using memory_buf_t = fmt::basic_memory_buffer<char, 250>;
template <typename... Args>
using format_string_t = fmt::format_string<Args...>;
template <class T>
using remove_cvref_t = typename std::remove_cv<typename std::remove_reference<T>::type>::type;
template <typename Char>
using fmt_runtime_string = fmt::runtime_format_string<Char>;
template <class T, class Char = char>
struct is_convertible_to_basic_format_string
    : std::integral_constant<bool,
                             std::is_convertible<T, fmt::basic_string_view<Char>>::value ||
                                 std::is_same<remove_cvref_t<T>, fmt_runtime_string<Char>>::value> {
};
template <class T>
struct is_convertible_to_any_format_string
    : std::integral_constant<bool,
                             is_convertible_to_basic_format_string<T, char>::value ||
                                 is_convertible_to_basic_format_string<T, wchar_t>::value> {};
using level_t = std::atomic<int>;
namespace level {
enum level_enum : int {
    trace = 0,
    debug = 1,
    info = 2,
    warn = 3,
    err = 4,
    critical = 5,
    off = 6,
    n_levels
};
           const string_view_t &to_string_view(spdlog::level::level_enum l) noexcept;
           const char *to_short_c_str(spdlog::level::level_enum l) noexcept;
           spdlog::level::level_enum from_str(const std::string &name) noexcept;
}
enum class color_mode { always, automatic, never };
enum class pattern_time_type {
    local,
    utc
};
class spdlog_ex : public std::exception {
public:
    explicit spdlog_ex(std::string msg);
    spdlog_ex(const std::string &msg, int last_errno);
    const char *what() const noexcept override;
private:
    std::string msg_;
};
[[noreturn]] void throw_spdlog_ex(const std::string &msg, int last_errno);
[[noreturn]] void throw_spdlog_ex(std::string msg);
struct source_loc {
    constexpr source_loc() = default;
    constexpr source_loc(const char *filename_in, int line_in, const char *funcname_in)
        : filename{filename_in},
          line{line_in},
          funcname{funcname_in} {}
    constexpr bool empty() const noexcept { return line <= 0; }
    const char *filename{nullptr};
    int line{0};
    const char *funcname{nullptr};
};
struct file_event_handlers {
    file_event_handlers()
        : before_open(nullptr),
          after_open(nullptr),
          before_close(nullptr),
          after_close(nullptr) {}
    std::function<void(const filename_t &filename)> before_open;
    std::function<void(const filename_t &filename, std::FILE *file_stream)> after_open;
    std::function<void(const filename_t &filename, std::FILE *file_stream)> before_close;
    std::function<void(const filename_t &filename)> after_close;
};
}
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
namespace spdlog {
namespace details {
class periodic_worker {
public:
    template <typename Rep, typename Period>
    std::thread &get_thread() { return worker_thread_; }
    periodic_worker(const periodic_worker &) = delete;
    periodic_worker &operator=(const periodic_worker &) = delete;
    ~periodic_worker();
private:
    bool active_;
    std::thread worker_thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
};
}
}
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
namespace spdlog {
class logger;
namespace details {
class thread_pool;
class registry {
public:
    using log_levels = std::unordered_map<std::string, level::level_enum>;
    registry(const registry &) = delete;
    registry &operator=(const registry &) = delete;
    void register_logger(std::shared_ptr<logger> new_logger);
    void register_or_replace(std::shared_ptr<logger> new_logger);
    void initialize_logger(std::shared_ptr<logger> new_logger);
    std::shared_ptr<logger> get(const std::string &logger_name);
    std::recursive_mutex &tp_mutex();
    void set_automatic_registration(bool automatic_registration);
    void set_levels(log_levels levels, level::level_enum *global_level);
    static registry &instance();
    void apply_logger_env_levels(std::shared_ptr<logger> new_logger);
private:
    registry();
    ~registry();
    void throw_if_exists_(const std::string &logger_name);
    void register_logger_(std::shared_ptr<logger> new_logger);
    void register_or_replace_(std::shared_ptr<logger> new_logger);
    bool set_level_from_cfg_(logger *logger);
    std::mutex logger_map_mutex_, flusher_mutex_;
    std::recursive_mutex tp_mutex_;
    std::unordered_map<std::string, std::shared_ptr<logger>> loggers_;
    log_levels log_levels_;
    std::unique_ptr<formatter> formatter_;
    spdlog::level::level_enum global_log_level_ = level::info;
    level::level_enum flush_level_ = level::off;
    err_handler err_handler_;
    std::shared_ptr<thread_pool> tp_;
    std::unique_ptr<periodic_worker> periodic_flusher_;
    std::shared_ptr<logger> default_logger_;
    bool automatic_registration_ = true;
    size_t backtrace_n_messages_ = 0;
};
}
}
namespace spdlog {
class logger;
struct synchronous_factory {
    template <typename Sink, typename... SinkArgs>
    static std::shared_ptr<spdlog::logger> create(std::string logger_name, SinkArgs &&...args) {
        auto sink = std::make_shared<Sink>(std::forward<SinkArgs>(args)...);
        auto new_logger = std::make_shared<spdlog::logger>(std::move(logger_name), std::move(sink));
        details::registry::instance().initialize_logger(new_logger);
        return new_logger;
    }
};
}
#include <cassert>
#include <vector>
namespace spdlog {
namespace details {
template <typename T>
class circular_q {
    size_t max_items_ = 0;
    typename std::vector<T>::size_type head_ = 0;
    typename std::vector<T>::size_type tail_ = 0;
    size_t overrun_counter_ = 0;
    std::vector<T> v_;
public:
    size_t size() const {
        if (tail_ >= head_) {
            return tail_ - head_;
        } else {
            return max_items_ - (head_ - tail_);
        }
    }
    const T &at(size_t i) const {
        ((void)( (!!(i < size())) || (_wassert(L"i < size()", L"circular_q.h", (unsigned)(77)), 0)) );
        return v_[(head_ + i) % max_items_];
    }
    void pop_front() { head_ = (head_ + 1) % max_items_; }
    bool empty() const { return tail_ == head_; }
    bool full() const {
        if (max_items_ > 0) {
            return ((tail_ + 1) % max_items_) == head_;
        }
        return false;
    }
    size_t overrun_counter() const { return overrun_counter_; }
    void reset_overrun_counter() { overrun_counter_ = 0; }
};
}
}
#include <string>
namespace spdlog {
namespace details {
struct log_msg {
    log_msg() = default;
    log_msg(log_clock::time_point log_time,
            source_loc loc,
            string_view_t logger_name,
            level::level_enum lvl,
            string_view_t msg);
    log_msg(source_loc loc, string_view_t logger_name, level::level_enum lvl, string_view_t msg);
    log_msg(string_view_t logger_name, level::level_enum lvl, string_view_t msg);
    log_msg(const log_msg &other) = default;
    log_msg &operator=(const log_msg &other) = default;
    string_view_t logger_name;
    level::level_enum level{level::off};
    log_clock::time_point time;
    size_t thread_id{0};
    mutable size_t color_range_start{0};
    mutable size_t color_range_end{0};
    source_loc source;
    string_view_t payload;
};
}
}
namespace spdlog {
namespace details {
class log_msg_buffer : public log_msg {
    memory_buf_t buffer;
    void update_string_views();
public:
    log_msg_buffer() = default;
    explicit log_msg_buffer(const log_msg &orig_msg);
    log_msg_buffer(const log_msg_buffer &other);
    log_msg_buffer(log_msg_buffer &&other) noexcept;
    log_msg_buffer &operator=(const log_msg_buffer &other);
    log_msg_buffer &operator=(log_msg_buffer &&other) noexcept;
};
}
}
#include <atomic>
#include <functional>
#include <mutex>
namespace spdlog {
namespace details {
class backtracer {
    mutable std::mutex mutex_;
    std::atomic<bool> enabled_{false};
    circular_q<log_msg_buffer> messages_;
public:
    backtracer() = default;
    backtracer(const backtracer &other);
    backtracer(backtracer &&other) noexcept;
    backtracer &operator=(backtracer other);
    void enable(size_t size);
    void disable();
    bool enabled() const;
    void push_back(const log_msg &msg);
    bool empty() const;
    void foreach_pop(std::function<void(const details::log_msg &)> fun);
};
}
}
#include <vector>
namespace spdlog {
class logger {
public:
    explicit logger(std::string name)
        : name_(std::move(name)),
          sinks_() {}
    template <typename It>
    logger(std::string name, It begin, It end)
        : name_(std::move(name)),
          sinks_(begin, end) {}
    logger(std::string name, sink_ptr single_sink)
        : logger(std::move(name), {std::move(single_sink)}) {}
    logger(std::string name, sinks_init_list sinks)
        : logger(std::move(name), sinks.begin(), sinks.end()) {}
protected:
    std::string name_;
    std::vector<sink_ptr> sinks_;
    spdlog::level_t level_{level::info};
    spdlog::level_t flush_level_{level::off};
    err_handler custom_err_handler_{nullptr};
    details::backtracer tracer_;
    void log_it_(const details::log_msg &log_msg, bool log_enabled, bool traceback_enabled);
    virtual void sink_it_(const details::log_msg &msg);
    virtual void flush_();
    void dump_backtrace_();
    bool should_flush_(const details::log_msg &msg);
    void err_handler_(const std::string &msg);
};
void swap(logger &a, logger &b);
}
#include <chrono>
#include <functional>
#include <memory>
namespace spdlog {
class formatter {
public:
    virtual ~formatter() = default;
    virtual void format(const details::log_msg &msg, memory_buf_t &dest) = 0;
    virtual std::unique_ptr<formatter> clone() const = 0;
};
}
namespace spdlog {
namespace sinks {
class sink {
public:
    virtual ~sink() = default;
    virtual void log(const details::log_msg &msg) = 0;
    virtual void flush() = 0;
    virtual void set_pattern(const std::string &pattern) = 0;
    virtual void set_formatter(std::unique_ptr<spdlog::formatter> sink_formatter) = 0;
    void set_level(level::level_enum log_level);
    level::level_enum level() const;
    bool should_log(level::level_enum msg_level) const;
protected:
    level_t level_{level::trace};
};
}
}
namespace spdlog {
namespace sinks {
template <typename Mutex>
class base_sink : public sink {
public:
    base_sink();
    explicit base_sink(std::unique_ptr<spdlog::formatter> formatter);
    ~base_sink() override = default;
    base_sink(const base_sink &) = delete;
    base_sink(base_sink &&) = delete;
    base_sink &operator=(const base_sink &) = delete;
    base_sink &operator=(base_sink &&) = delete;
    void log(const details::log_msg &msg) final override;
    void flush() final override;
    void set_pattern(const std::string &pattern) final override;
    void set_formatter(std::unique_ptr<spdlog::formatter> sink_formatter) final override;
protected:
    std::unique_ptr<spdlog::formatter> formatter_;
    Mutex mutex_;
    virtual void sink_it_(const details::log_msg &msg) = 0;
    virtual void flush_() = 0;
    virtual void set_pattern_(const std::string &pattern);
    virtual void set_formatter_(std::unique_ptr<spdlog::formatter> sink_formatter);
};
}
}
#include <mutex>
namespace spdlog {
namespace details {
struct console_mutex {
    using mutex_t = std::mutex;
    static mutex_t &mutex() {
        static mutex_t s_mutex;
        return s_mutex;
    }
};
struct console_nullmutex {
    using mutex_t = null_mutex;
    static mutex_t &mutex() {
        static mutex_t s_mutex;
        return s_mutex;
    }
};
}
}
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
namespace spdlog {
namespace sinks {
template <typename ConsoleMutex>
class wincolor_sink : public sink {
public:
    wincolor_sink(void *out_handle, color_mode mode);
    ~wincolor_sink() override;
    wincolor_sink(const wincolor_sink &other) = delete;
    wincolor_sink &operator=(const wincolor_sink &other) = delete;
    void set_color(level::level_enum level, std::uint16_t color);
    void log(const details::log_msg &msg) final override;
    void flush() final override;
    void set_pattern(const std::string &pattern) override final;
    void set_formatter(std::unique_ptr<spdlog::formatter> sink_formatter) override final;
    void set_color_mode(color_mode mode);
protected:
    using mutex_t = typename ConsoleMutex::mutex_t;
    void *out_handle_;
    mutex_t &mutex_;
    bool should_do_colors_;
    std::unique_ptr<spdlog::formatter> formatter_;
    std::array<std::uint16_t, level::n_levels> colors_;
    std::uint16_t set_foreground_color_(std::uint16_t attribs);
    void print_range_(const memory_buf_t &formatted, size_t start, size_t end);
    void write_to_file_(const memory_buf_t &formatted);
    void set_color_mode_impl(color_mode mode);
};
template <typename ConsoleMutex>
class wincolor_stdout_sink : public wincolor_sink<ConsoleMutex> {
public:
    explicit wincolor_stdout_sink(color_mode mode = color_mode::automatic);
};
template <typename ConsoleMutex>
class wincolor_stderr_sink : public wincolor_sink<ConsoleMutex> {
public:
    explicit wincolor_stderr_sink(color_mode mode = color_mode::automatic);
};
using wincolor_stdout_sink_mt = wincolor_stdout_sink<details::console_mutex>;
using wincolor_stdout_sink_st = wincolor_stdout_sink<details::console_nullmutex>;
using wincolor_stderr_sink_mt = wincolor_stderr_sink<details::console_mutex>;
using wincolor_stderr_sink_st = wincolor_stderr_sink<details::console_nullmutex>;
}
}
namespace spdlog {
namespace sinks {
using stdout_color_sink_mt = wincolor_stdout_sink_mt;
using stdout_color_sink_st = wincolor_stdout_sink_st;
using stderr_color_sink_mt = wincolor_stderr_sink_mt;
using stderr_color_sink_st = wincolor_stderr_sink_st;
}
template <typename Factory = spdlog::synchronous_factory>
std::shared_ptr<logger> stdout_color_mt(const std::string &logger_name,
                                        color_mode mode = color_mode::automatic);
template <typename Factory = spdlog::synchronous_factory>
std::shared_ptr<logger> stdout_color_st(const std::string &logger_name,
                                        color_mode mode = color_mode::automatic);
template <typename Factory = spdlog::synchronous_factory>
std::shared_ptr<logger> stderr_color_mt(const std::string &logger_name,
                                        color_mode mode = color_mode::automatic);
template <typename Factory = spdlog::synchronous_factory>
std::shared_ptr<logger> stderr_color_st(const std::string &logger_name,
                                        color_mode mode = color_mode::automatic);
}
export module log_mod;
import std;
namespace lib::log {
namespace {
std::vector<std::shared_ptr<spdlog::logger>>& loggers() {
    static auto* const all = [] {
        auto sink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
        auto lg = std::make_shared<spdlog::logger>("lib", sink);
        auto* list = new std::vector<std::shared_ptr<spdlog::logger>>; // never deleted
        list->push_back(std::move(lg));
        return list;
    }();
}
class FileSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    explicit FileSink(std::ofstream out) : m_out{std::move(out)} {}
    void sink_it_(const spdlog::details::log_msg& msg) override {
    }
    void flush_() override { m_out.flush(); }
    std::ofstream m_out;
};
} // namespace
bool addFileSink(const std::filesystem::path& path) {
    try {
        std::ofstream out{path, std::ios::binary | std::ios::app};
        auto sink = std::make_shared<FileSink>(std::move(out));
    } catch (const std::exception& e) { // spdlog::spdlog_ex, out of memory
    }
}
} // namespace lib::log
