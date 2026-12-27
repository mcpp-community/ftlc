export module u;
import m;
export int u_use() { S<int> s{1}; return s.get() + s.as<long>() + S<int>::hits; }
