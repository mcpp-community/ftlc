export module m;
export template <class T, int N = sizeof(T)>
static int f(T) { return N; }
