module m;
import std;
namespace app::ir {
struct Addressed {
    int n;
    Addressed(const Function& f, auto add) : n(add(f.value)) {}
};
}
int run(int value) {
    app::ir::Function f{value};
    return std::make_unique<app::ir::Addressed>(f, [](int x) { return x + 1; })->n;
}
