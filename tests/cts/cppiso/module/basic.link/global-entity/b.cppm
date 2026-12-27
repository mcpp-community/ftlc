export module b;
export extern "C++" {
struct Node { int depth; };
int depth_of(const Node* n) { return n->depth; }
}
