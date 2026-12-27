#include <cstdio>
import a;
import b;
int main() {
    Node n{7};
    std::printf("%d %d\n", depth_of(&n), same(&n, &n));
}
