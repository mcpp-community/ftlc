#pragma once
inline int from_header() { return 4; }
inline int counter = 2;
namespace ns { inline int nsf(int a) { return a; } inline int nsf(double) { return 9; } }
