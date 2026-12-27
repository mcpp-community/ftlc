#include <cstdio>
import m;
import other;
int main() {
    enum lib::resources r = lib::preference();
    lib::options o;
    std::printf("%d %d %d %d\n", lib::resources(2), int(r), int(o.wanted), other::resources::count);
}
