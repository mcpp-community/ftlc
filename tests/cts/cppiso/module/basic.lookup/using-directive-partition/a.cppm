export module m:a;
namespace lib { int f() { return 3; } }
using namespace lib;
export int a() { return f(); }
