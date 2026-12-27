#include <cstdio>
import m;
int main() {
    lib::Item a{10};
    lib::Other b{20};
    std::printf("%d\n", lib::twice(lib::total(a, b)));
}
