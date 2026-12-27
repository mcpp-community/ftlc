export module m;
import std;
export int value();
export int missing(std::string_view s) { return s.find('x') == std::string_view::npos ? 1 : 0; }
