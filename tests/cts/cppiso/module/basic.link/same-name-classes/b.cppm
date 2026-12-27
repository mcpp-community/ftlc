export module b;
struct S { long w = 2, z = 0; };
export int fb() { return int(S{}.w); }
