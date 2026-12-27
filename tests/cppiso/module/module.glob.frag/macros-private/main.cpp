import m;
#ifdef LEAK
#error macro leaked
#endif
int main() { return f(); }
