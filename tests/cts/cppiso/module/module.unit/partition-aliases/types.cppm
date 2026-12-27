export module m:types;
export namespace lib {
struct Node { int value; };
enum { First = 1 };
namespace detail {
inline int twice(int v) { return 2 * v; }
}
}
