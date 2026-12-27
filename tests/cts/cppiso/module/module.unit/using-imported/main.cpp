#include <cstdio>
import m;
int main() {
    app::Key k{app::epoch};
    app::Tier t = app::Tier::high;
    std::printf("%d %d %d\n", app::total(), k.n, int(t));
}
