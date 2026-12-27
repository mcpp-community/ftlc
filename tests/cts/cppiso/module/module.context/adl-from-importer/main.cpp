import m;
namespace u { struct X {}; int look(X) { return 0; } }
int main() { return call(u::X{}); }
