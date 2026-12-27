module;
#include "h.h"
export module m;
export int f() { return from_header() + counter + ns::nsf(1); }
