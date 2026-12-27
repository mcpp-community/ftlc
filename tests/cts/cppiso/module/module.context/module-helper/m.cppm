export module m;
int helper() { return 0; }
export template <class T> int call(T) { return helper(); }
