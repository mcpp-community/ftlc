export module m:base;
import std;
export namespace app {
template <class Signature> using Function = std::function<Signature>;
}
