export module m;
export struct S;
export S* make();
module :private;
struct S { int x; };
S* make() { static S s{0}; return &s; }
