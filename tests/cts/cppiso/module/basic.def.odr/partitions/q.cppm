module;
#include "h.h"
export module m:q;
export int q_bump() { return bump(); }
export template <class T> int q_slot() { return ++slot<T>(); }
