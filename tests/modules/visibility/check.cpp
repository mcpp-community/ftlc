// Defining check() redeclares an imported function, then picks among the imported overloads.
module diag;
int check(Loc at) { return report(at, "boom") + report("x"); }  // 41 + 1
