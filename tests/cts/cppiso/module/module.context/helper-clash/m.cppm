export module m;
int helper(long) { return 0; }
export template <class T> int call(T t) { return helper(t); }
