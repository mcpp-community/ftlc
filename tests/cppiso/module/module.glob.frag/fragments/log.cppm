module;
#include <cstdio>
#include <cstring>
#define LOCAL_LIMIT 4
export module app.log;
export int clipped(const char* s) {
    int n = static_cast<int>(std::strlen(s));
    return n > LOCAL_LIMIT ? LOCAL_LIMIT : n;
}
export void line(const char* s);
module :private;
void line(const char* s) { std::printf("%.*s\n", clipped(s), s); }
