export module m;
namespace lib { int f() { return 3; } }
using namespace lib;
export int g();
