#include <cstdio>
import app.log;
#ifdef LOCAL_LIMIT
#error macros must not cross module boundaries
#endif
int main() {
    line("modules");
    std::printf("%d\n", clipped("ab"));
}
