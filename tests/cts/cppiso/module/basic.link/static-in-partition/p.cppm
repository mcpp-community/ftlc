export module m:p;
static int low() { return 0; }
export struct S { int f() { return low(); } };
