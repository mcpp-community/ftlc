export module m;
export namespace lib {
enum class resources { low, high };
int resources(int which) { return which + 40; }
enum resources preference() { return resources::high; }
struct options {
    enum resources wanted = resources::high;
};
}
