export module a;
export extern "C++" {
struct Node;
int depth_of(const Node* n);
}
export inline bool same(const Node* x, const Node* y) { return x == y; }
