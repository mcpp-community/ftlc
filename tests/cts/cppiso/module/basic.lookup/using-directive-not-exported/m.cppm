export module m;
namespace lib { export int count = 7; export int f() { return 1; } }
using namespace lib;
export int g() { return f() + count; }
