module;
#include "h.h"
export module m:p;
export int p_bump() { return bump(); }
export template <class T> int p_slot() { return ++slot<T>(); }
