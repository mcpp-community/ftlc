module;
#include <cstdio>
export module reg;
export struct Tracer {
    Tracer(const char* name) { std::puts(name); }
};
export Tracer first{"reg"};
