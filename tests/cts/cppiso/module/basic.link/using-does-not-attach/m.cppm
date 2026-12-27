module;
#include "internal.h"
export module m;
export using ::stream;
export using ::internal_s;
export using ::internal;
export int call() {
    stream s = {};
    return init(&s);
}
