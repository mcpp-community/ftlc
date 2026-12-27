namespace a { int v = 0; }
int main() { namespace b = a; struct C { int get() { return b::v; } }; return C{}.get(); }
