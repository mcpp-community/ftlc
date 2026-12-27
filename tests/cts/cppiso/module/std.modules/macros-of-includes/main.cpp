import std;
import m;
#if defined(NULL) || defined(INT_MAX) || defined(errno)
#error a library macro is visible
#endif
#define TWICE(x) ((x) * 2)
static_assert(__cplusplus > 202002L && __LINE__ > 0);
int main() { std::println("{} {}", TWICE(21), positive()); }
