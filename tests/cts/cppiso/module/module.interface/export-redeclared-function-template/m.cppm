export module m;
template <class T> int f(T);
export template <class T> int f(T) { return 0; }
