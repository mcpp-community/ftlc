export module n;
int counter = 100;
void bump() { counter += 1; }
export int other() {
    bump();
    return counter;
}
