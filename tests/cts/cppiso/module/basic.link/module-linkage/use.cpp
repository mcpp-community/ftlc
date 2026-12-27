module m;
struct Impl;
extern int counter;
Impl* make();
int value(Impl*);
void bump();
int run() {
    bump();
    return value(make()) + counter;
}
