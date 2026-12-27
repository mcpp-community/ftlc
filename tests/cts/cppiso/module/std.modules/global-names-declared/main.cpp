import std;
extern "C" int puts(const char*);
using std::printf;
int main() {
  ::puts("puts");
  ::printf("printf\n");
}
