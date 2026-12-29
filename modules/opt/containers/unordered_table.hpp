// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// The table behind the unordered containers. Elements are nodes that never move, linked in the order they were
// inserted. They are found through an index of chunks of one cache line: a byte of tag for each of 7 node pointers. A
// lookup compares a chunk's tags at once and reads only the nodes whose tag matches. An element whose home chunk is full goes
// on along the probe sequence, and every chunk it passes counts it, so that a lookup stops at the first chunk that
// nothing passed. The equal keys of the multi containers follow each other in the list, and the index holds the first.
//
// The buckets of the standard interface are the top bits of an element's code, 4 buckets to a home chunk.

//@section unordered_map unordered_set
template <class T> struct hash;
unsigned long __ftl_hash_bytes(const char* p, long len);

struct __ftl_uchunk {
  unsigned long long tags;  // a byte per slot, 0 when it is empty; the last one counts the elements that passed
  void* slot[7];
};

// `count` empty chunks on cache lines. They are cleared in order here: left to first touch, a large table faults its
// pages at random during the inserts, which costs more.
__attribute__((noinline)) inline __ftl_uchunk* __ftl_chunks(unsigned long count, void (*undo)(void*), void* arg) {
  void* p = malloc(count * sizeof(__ftl_uchunk) + 64);
  if (!p) {
    if (undo) undo(arg);
    throw bad_alloc();
  }
  __ftl_uchunk* c = (__ftl_uchunk*)(((unsigned long long)p + 64) & ~63ULL);
  ((void**)c)[-1] = p;
  return (__ftl_uchunk*)__builtin_memset(c, 0, count * sizeof(__ftl_uchunk));
}
inline void __ftl_chunks_free(__ftl_uchunk* c) { free(((void**)c)[-1]); }

// The high bit of each zero byte of x. Exact up to the lowest: above it, a byte equal to 1 may be flagged too. In a
// search such a byte is an occupied slot, as tags have their high bit set; a search for a free slot takes the lowest.
inline unsigned long long __ftl_zero_bytes(unsigned long long x) {
  return (x - 0x0101010101010101ULL) & ~x & 0x8080808080808080ULL;
}
inline constexpr unsigned long long __ftl_slot_bits = 0x0080808080808080ULL;
inline constexpr unsigned long long __ftl_code_mul = 0x9d0c6a52c20bd06fULL;
inline unsigned char __ftl_utag(unsigned long long c) { return (unsigned char)(0x80 | (c >> 32 & 0x7f)); }

// What follows is shared by the tables, so that a program holds a few copies of it and not one for every kind of table.
// It reads a node by offset: the link forward, the link back and the code come first, whatever the node holds.
inline void* __ftl_unext(const void* p) {
  void* v;
  __builtin_memcpy(&v, p, 8);
  return v;
}
inline unsigned long long __ftl_uword(const void* p, long at) {
  unsigned long long v;
  __builtin_memcpy(&v, (const char*)p + at, 8);
  return v;
}

// `at` is the home chunk and `mask` the number of chunks less one.
__attribute__((noinline)) inline void __ftl_index_add(__ftl_uchunk* b, unsigned long long mask, unsigned long long at,
                                                      unsigned char t, void* p) {
  for (unsigned long long step = 1;; at = (at + step++) & mask) {
    __ftl_uchunk& k = b[at];
    unsigned char* tag = (unsigned char*)&k.tags;
    if (unsigned long long m = __ftl_zero_bytes(k.tags) & __ftl_slot_bits) {
      int i = __builtin_ctzll(m) >> 3;
      tag[i] = t;
      k.slot[i] = p;
      return;
    }
    if (tag[7] != 255) tag[7]++;
  }
}
__attribute__((noinline)) inline void __ftl_index_remove(__ftl_uchunk* b, unsigned long long mask, unsigned long long at,
                                                         const void* p) {
  for (unsigned long long step = 1;; at = (at + step++) & mask) {
    __ftl_uchunk& k = b[at];
    unsigned char* tag = (unsigned char*)&k.tags;
    for (int i = 0; i < 7; ++i)
      if (k.slot[i] == p && tag[i]) {
        tag[i] = 0;
        return;
      }
    if (tag[7] != 255) tag[7]--;
  }
}
__attribute__((noinline)) inline void __ftl_index_replace(__ftl_uchunk* b, unsigned long long mask, unsigned long long at,
                                                          const void* old, void* now) {
  for (unsigned long long step = 1;; at = (at + step++) & mask) {
    __ftl_uchunk& k = b[at];
    const unsigned char* tag = (const unsigned char*)&k.tags;
    for (int i = 0; i < 7; ++i)
      if (k.slot[i] == old && tag[i]) {
        k.slot[i] = now;
        return;
      }
  }
}
// The code of a node: the one it keeps, or that of an integer or pointer key at offset `off`.
struct __ftl_code_kept {
  unsigned long long operator()(const void* p) const { return __ftl_uword(p, 16); }
};
template <class I, long off> struct __ftl_code_of_key {
  unsigned long long operator()(const void* p) const {
    I k;
    __builtin_memcpy(&k, (const char*)p + off, sizeof(I));
    return (unsigned long)k * __ftl_code_mul;
  }
};
// Fills an empty index from the list. The home chunk of each element is fetched a few elements ahead of its turn, so
// that the misses of a large table overlap. An element with the low bit of its back link set is not held.
[[gnu::noinline]] template <class C>
void __ftl_index_fill(__ftl_uchunk* b, unsigned long long mask, int sh, void* head, C code) {
  constexpr unsigned ahead = 16;
  void* pending[ahead];
  unsigned long long codes[ahead];
  unsigned long at = 0;
  for (void* p = head; p; p = __ftl_unext(p)) {
    if (__ftl_uword(p, 8) & 1) continue;
    unsigned long long c = code(p);
    __builtin_prefetch(b + (c >> (sh + 2)), 1);
    if (at >= ahead) {
      unsigned long long d = codes[at % ahead];
      __ftl_index_add(b, mask, d >> (sh + 2), __ftl_utag(d), pending[at % ahead]);
    }
    pending[at % ahead] = p;
    codes[at % ahead] = c;
    ++at;
  }
  for (unsigned long i = at > ahead ? at - ahead : 0; i < at; ++i) {
    unsigned long long d = codes[i % ahead];
    __ftl_index_add(b, mask, d >> (sh + 2), __ftl_utag(d), pending[i % ahead]);
  }
}
// The node of code c whose key, at offset `off`, equals k. `coded` nodes keep their codes, which are compared first.
template <class K, bool coded, long off>
void* __ftl_table_find(const __ftl_uchunk* b, unsigned long nb, int sh, void* head, unsigned long long c, const K& k) {
  auto is = [&](const void* p) {
    if constexpr (coded) return __ftl_uword(p, 16) == c && *(const K*)((const char*)p + off) == k;
    else return *(const K*)((const char*)p + off) == k;
  };
  if (nb == 2) {
    for (void* p = head; p; p = __ftl_unext(p))
      if (is(p)) return p;
    return nullptr;
  }
  unsigned long long want = 0x0101010101010101ULL * __ftl_utag(c);
  unsigned long long mask = (nb >> 2) - 1, at = c >> (sh + 2);
  for (unsigned long long step = 1; step <= mask + 1; at = (at + step++) & mask) {
    const __ftl_uchunk& n = b[at];
    for (unsigned long long m = __ftl_zero_bytes(n.tags ^ want) & __ftl_slot_bits; m; m &= m - 1) {
      void* p = n.slot[__builtin_ctzll(m) >> 3];
      if (is(p)) return p;
    }
    if (!(n.tags >> 56)) break;
  }
  return nullptr;
}

template <class K, class H> constexpr bool __ftl_hcache =
    !(is_same_v<H, hash<K>> && (is_integral_v<K> || ((is_enum_v<K> || is_pointer_v<K>)
                                                    && requires(const H& h, const K& k) { { h(k) } noexcept; })));
// The shared routines read next, back and code by offset: they stay first.
template <class K, class V, bool C>
struct __ftl_cnode {
  __ftl_cnode* next;
  unsigned long long back;  // the node before; bit 0 says its key is equal, so that the index does not hold this one
  unsigned long long code;
  pair<K, V> kv;
};
template <class K, class V>
struct __ftl_cnode<K, V, false> {
  __ftl_cnode* next;
  unsigned long long back;
  pair<K, V> kv;
};
// Adds a key that is not there. Out of line, so that finding one that is stays small enough to be inlined into the
// caller's loop; a free function, because the library's member functions do not keep a noinline.
[[gnu::noinline]] template <bool mv, class T, class K, class Node>
Node* __ftl_table_add(T* t, const K& k, unsigned long long c, Node* f, Node* hint) {
  t->grow();
  Node* nd = t->template newKey<mv>(k);
  t->attach(nd, c, f, hint);
  return nd;
}
template <class K, class V, class H = hash<K>, class E = equal_to<K>, bool M = false>
struct __ftl_otable : __ftl_value_maker<__ftl_otable<K, V, H, E, M>, __ftl_cnode<K, V, __ftl_hcache<K, H>>, V> {
  using __ftl_lazy_members = void;
  using __ftl_relocatable = void;
  __ftl_no_unique_address H __h{};
  __ftl_no_unique_address E __e{};
  __ftl_otable() {}
  __ftl_otable(const H& h, const E& e) : __h(h), __e(e) {}
  static constexpr bool __plain_eq = is_same_v<E, equal_to<K>> && requires { typename E::__ftl_primary; };
  bool __eq(const K& a, const K& b) const {
    if constexpr (__plain_eq) return a == b;
    else return __e(a, b);
  }
  static constexpr bool cache = __ftl_hcache<K, H>;
  typedef __ftl_cnode<K, V, __ftl_hcache<K, H>> Node;
  __ftl_uchunk* b = nullptr;  // nb / 4 chunks, none while nb == 2: then the list is searched
  unsigned long nb = 2;
  int sh = 63;                // 64 - log2(nb)
  int ls = 0;
  long n = 0;
  Node* head = nullptr;
  Node* tail = nullptr;
  static constexpr long tiny = 4;
  unsigned long long code(const K& k) const { return __h(k) * __ftl_code_mul; }
  // Where a node holds its key, and whether a node's code can be had without this table's hash.
  static constexpr long __key_at =
      ((cache ? 24 : 16) + alignof(pair<K, V>) - 1) / alignof(pair<K, V>) * alignof(pair<K, V>);
  static constexpr bool __shared_code = cache || requires { requires is_same_v<typename H::__ftl_primary, K>; };
  static auto __code_reader() {
    if constexpr (cache) return __ftl_code_kept{};
    else return __ftl_code_of_key<conditional_t<is_pointer_v<K>, unsigned long, K>, __key_at>{};
  }
  unsigned long long codeOf(const Node* p) const {
    if constexpr (cache) return p->code;
    else return code(p->kv.first);
  }
  unsigned long long codeFrom(const Node* p) const {
    if constexpr (cache && is_empty_v<H>) return p->code;
    else return code(p->kv.first);
  }
  // The link back. Only the multi containers set its low bit; one kind of node serves them and the others, as node
  // handles move between the two.
  static Node* __prev(const Node* p) { return (Node*)(M ? p->back & ~1ULL : p->back); }
  static bool __follows(const Node* p) { return M && (p->back & 1); }
  static void __set_prev(Node* p, Node* q) { p->back = (unsigned long long)q | (M ? p->back & 1 : 0); }
  static unsigned char __tag(unsigned long long c) { return __ftl_utag(c); }

  // The first of a group of equal keys, of code c, that `is` accepts.
  template <class P> Node* __scan(unsigned long long c, P is) const {
    if (nb == 2) {
      for (Node* p = head; p; p = p->next)
        if (is(p)) return p;
      return nullptr;
    }
    unsigned long long want = 0x0101010101010101ULL * __tag(c);
    unsigned long long mask = (nb >> 2) - 1, at = c >> (sh + 2);
    for (unsigned long long step = 1; step <= mask + 1; at = (at + step++) & mask) {
      const __ftl_uchunk& k = b[at];
      for (unsigned long long m = __ftl_zero_bytes(k.tags ^ want) & __ftl_slot_bits; m; m &= m - 1) {
        Node* p = (Node*)k.slot[__builtin_ctzll(m) >> 3];
        if (is(p)) return p;
      }
      if (!(k.tags >> 56)) break;
    }
    return nullptr;
  }
  Node* findCode(const K& k, unsigned long long c) const {
    if constexpr (__plain_eq) {
      return (Node*)__ftl_table_find<K, cache, __key_at>(b, nb, sh, head, c, k);
    } else {
      return __scan(c, [&](const Node* p) {
        if constexpr (cache) return p->code == c && __eq(p->kv.first, k);
        else return __eq(p->kv.first, k);
      });
    }
  }
  Node* find(const K& k) const { return findCode(k, code(k)); }
  template <class Q> Node* findT(const Q& q) const {
    unsigned long long c = __h(q) * __ftl_code_mul;
    return __scan(c, [&](const Node* p) {
      if constexpr (cache) return p->code == c && __e(p->kv.first, q);
      else return __e(p->kv.first, q);
    });
  }
  Node* findChars(const char* p, long len) const {
#ifdef __FTL_STRICT_STD
    unsigned long long c = __ftl_hash_bytes(p, len) * __ftl_code_mul;
#else
    unsigned long long c = __ftl_hash_str(p, len) * __ftl_code_mul;
#endif
    return __scan(c, [&](const Node* q) {
      return q->code == c && __ftl_str_eq_raw((__ftl_string*)(void*)&q->kv.first, p, len);
    });
  }
  template <class Q>
  static constexpr bool __chars_probe = is_same_v<K, string> && is_same_v<H, hash<string>>
      && is_same_v<E, equal_to<string>>
      && (is_same_v<Q, const char*> || is_same_v<Q, char*> || is_same_v<Q, string_view>
          || (is_array_v<Q> && is_same_v<remove_cv_t<remove_extent_t<Q>>, char> && extent_v<Q> > 23));
  template <class Q> static long __probe_chars(const Q& q, const char*& p) {
    if constexpr (is_same_v<Q, string_view>) return p = q.data(), (long)q.size();
    else return p = q, (long)strlen(q);
  }
  template <class Q> Node* __findq(const Q& q) const {
    if constexpr (requires { typename H::is_transparent; typename E::is_transparent; } && !is_same_v<Q, K>) {
      return findT(q);
    } else if constexpr (__chars_probe<Q>) {
      const char* p;
      long len = __probe_chars(q, p);
      if (len > 22) return findChars(p, len);
      return find(K(p, (unsigned long)len));
    } else {
      return find(K(q));
    }
  }

  // The index. p is the first of its group, and c its code.
  void __index_add(Node* p, unsigned long long c) { __ftl_index_add(b, (nb >> 2) - 1, c >> (sh + 2), __tag(c), p); }
  void __index_remove(Node* p, unsigned long long c) { __ftl_index_remove(b, (nb >> 2) - 1, c >> (sh + 2), p); }
  void __index_replace(Node* old, Node* now, unsigned long long c) {
    __ftl_index_replace(b, (nb >> 2) - 1, c >> (sh + 2), old, now);
  }
  // Fills an empty index from the list.
  void __index_all() {
    if constexpr (__shared_code) {
      __ftl_index_fill(b, (nb >> 2) - 1, sh, (void*)head, __code_reader());
    } else {
      for (Node* p = head; p; p = p->next)
        if (!__follows(p)) __index_add(p, codeOf(p));
    }
  }

  void reindex(unsigned long cnt) {
    __ftl_uchunk* fresh = __ftl_chunks(cnt >> 2, nullptr, nullptr);
    if (nb != 2) __ftl_chunks_free(b);
    b = fresh;
    nb = cnt;
    sh = 64 - __builtin_ctzll(cnt);
    __index_all();
  }
  void __cap(unsigned long cnt, int s) const {
    if (cnt > (1ULL << 40) >> s) throw bad_alloc();
  }
  void reserve(unsigned long cnt) {
    __cap(cnt, ls);
    cnt <<= ls;
    if (cnt > (nb == 2 ? (unsigned long)(ls ? 0 : tiny) : nb))
      reindex((unsigned long)(16ULL << (cnt > 16 ? 60 - __builtin_clzll(cnt - 1) : 0)));
  }
  void grow() {
    if (nb == 2 ? n >= tiny || ls : (unsigned long)n << ls >= nb) reindex(nb == 2 ? 16 : nb * 2);
  }
  template <bool mv> Node* newKey(const K& k) {
    static_assert(!mv || is_move_constructible_v<K>, "this moves the key into the container, and the key type cannot be moved");
    Node* nd = (Node*)__ftl_node_make<Node>();
    __ftl_node_key<mv>(nd, __ftl_node_bytes<Node>, (void*)&nd->kv.first, k);
    return nd;
  }
  template <bool S, class... A> Node* make_node(A&&... a) {
    Node* nd = (Node*)__ftl_node_make<Node>();
    __ftl_node_guard sg{(char*)nd, __ftl_node_bytes<Node>};
    if constexpr (S) new ((void*)&nd->kv.first) K(static_cast<A&&>(a)...);
    else new ((void*)&nd->kv) __ftl_kv_of<K, V, A&&...>(static_cast<A&&>(a)...);
    sg.p = nullptr;
    return nd;
  }
  static void drop_made(void* p) { drop_node((Node*)p); }
  static void drop_node(Node* p) {
    p->kv.~pair();
    __ftl_node_free((char*)p, __ftl_node_bytes<Node>);
  }
  // The hint of a multi container, if it is one of k's group.
  Node* __near(Node* f, Node* hint, const K& k) const {
    if constexpr (M) return f && hint && __eq(hint->kv.first, k) ? hint : nullptr;
    else return nullptr;
  }
  template <bool mv = false> Node* insert(const K& k, bool multi = false, Node* hint = nullptr) {
    unsigned long long c = code(k);
    Node* f = findCode(k, c);
    if (f && !multi) return f;
    return __ftl_table_add<mv>(this, k, c, f, __near(f, hint, k));
  }
  Node* insertNode(Node* nd, bool multi, Node* hint = nullptr) {
    unsigned long long c = code(nd->kv.first);
    Node* f = findCode(nd->kv.first, c);
    if (f && !multi) return f;
    hint = __near(f, hint, nd->kv.first);
    grow();
    attach(nd, c, f, hint);
    return nd;
  }
  Node* insertMade(Node* nd, bool multi) {
    if constexpr (__plain_eq && requires(const H& h, const K& k) {
                    { h(k) } noexcept;
                    { k == k } noexcept;
                  }) {
      unsigned long long c = code(nd->kv.first);
      Node* f = findCode(nd->kv.first, c);
      if (f && !multi) return f;
      insertMadeAt(nd, c, f);
      return nd;
    } else {
      unsigned long long c;
      Node* f;
      try {
        c = code(nd->kv.first);
        f = findCode(nd->kv.first, c);
        if (!f || multi) grow();
      } catch (...) {
        drop_node(nd);
        throw;
      }
      if (f && !multi) return f;
      attach(nd, c, f, nullptr);
      return nd;
    }
  }
  void insertMadeAt(Node* nd, unsigned long long c, Node* f) {
    if constexpr (__builtin_ftl_exceptions()) {
      if (nb == 2 ? n >= tiny || ls : (unsigned long)n << ls >= nb) {
        unsigned long cnt = nb == 2 ? 16 : nb * 2;
        __ftl_uchunk* fresh = __ftl_chunks(cnt >> 2, drop_made, nd);
        if (nb != 2) __ftl_chunks_free(b);
        b = fresh;
        nb = cnt;
        sh = 64 - __builtin_ctzll(cnt);
        __index_all();
      }
    } else {
      grow();
    }
    attach(nd, c, f, nullptr);
  }
  void insertNodeAt(Node* nd, unsigned long long c, Node* f, Node* hint = nullptr) {
    grow();
    attach(nd, c, f, hint);
  }
  void attach(Node* nd, unsigned long long c, Node* f, Node* hint) {
    if constexpr (cache) nd->code = c;
    if constexpr (M) {
      if (f) return linkBefore(nd, c, hint ? hint->next : f, hint != nullptr);
    }
    nd->next = nullptr;
    nd->back = (unsigned long long)tail;
    if (tail) tail->next = nd;
    else head = nd;
    tail = nd;
    if (nb != 2) __index_add(nd, c);
    n++;
  }
  // Links nd before f, or at the end; used by the multi containers, which keep equal keys together. `same` says that
  // the node before has nd's key; without it, an f given is the first of the group of nd's key.
  void linkBefore(Node* nd, unsigned long long c, Node* f, bool same) {
    nd->next = f;
    Node* before = f ? __prev(f) : tail;
    nd->back = (unsigned long long)before;
    (before ? before->next : head) = nd;
    if (f) __set_prev(f, nd);
    else tail = nd;
    if (same) {
      nd->back |= 1;
    } else {
      if (f) {  // nd becomes the first of f's group
        f->back |= 1;
        if (nb != 2) __index_replace(f, nd, c);
      } else if (nb != 2) {
        __index_add(nd, c);
      }
    }
    n++;
  }
  void detach(Node* p) {
    if (!__follows(p)) {
      Node* next = p->next;
      if (M && next && __follows(next)) {
        next->back &= ~1ULL;
        if (nb != 2) __index_replace(p, next, codeOf(p));
      } else if (nb != 2) {
        __index_remove(p, codeOf(p));
      }
    }
    Node* before = __prev(p);
    if (before) before->next = p->next;
    else head = p->next;
    if (p->next) __set_prev(p->next, before);
    else tail = before;
    n--;
  }
  long erase(const K& k, bool multi = false) {
    Node* p = find(k);
    if (!p) return 0;
    Node* e = multi ? groupEnd(p) : p->next;
    long c = 0;
    while (p != e) {
      Node* nx = p->next;
      this->erase_node(p);
      c++;
      p = nx;
    }
    return c;
  }
  Node* groupEnd(Node* p) const {
    Node* e = p->next;
    while (e && __eq(e->kv.first, p->kv.first)) e = e->next;
    return e;
  }
  Node* first() const { return head; }
  void freeNodes() {
    for (Node* p = head; p;) {
      Node* nx = p->next;
      if constexpr (!(is_trivially_destructible_v<K> && is_trivially_destructible_v<V>)) p->kv.~pair();
      __ftl_node_free((char*)p, __ftl_node_bytes<Node>);
      p = nx;
    }
  }
  // Empties the index, before the list is dropped.
  void wipe() {
    if (nb == 2) return;
    if constexpr (cache || is_integral_v<K> || requires { requires is_same_v<typename H::__ftl_primary, K>; }) {
      if ((unsigned long)n * 4 < nb >> 2) {  // few elements in a large table: undo them one by one
        for (Node* p = head; p; p = p->next)
          if (!__follows(p)) __index_remove(p, codeOf(p));
        return;
      }
    }
    __builtin_memset((void*)b, 0, (nb >> 2) * sizeof(__ftl_uchunk));
  }
  void clear() {
    if (!n) return;
    wipe();
    freeNodes();
    head = tail = nullptr;
    n = 0;
  }
  struct spares {
    Node* p;
    ~spares() {
      for (Node* nx; p; p = nx) {
        nx = p->next;
        drop_node(p);
      }
    }
  };
  void assign(const __ftl_otable& o) {
    if (this == &o) return;
    clear();
    if (o.n) reserve((unsigned long)o.n);
    for (Node* s = o.head; s; s = s->next) {
      const bool same = M && tail && __eq(tail->kv.first, s->kv.first);
      Node* nd = (Node*)__ftl_node_make<Node>();
      __ftl_node_guard sg{(char*)nd, __ftl_node_bytes<Node>};
      new ((void*)&nd->kv) pair<K, V>(static_cast<const pair<K, V>&>(s->kv));
      sg.p = nullptr;
      unsigned long long c = o.codeOf(s);
      if constexpr (M) {
        if constexpr (cache) nd->code = c;
        linkBefore(nd, c, nullptr, same);
      } else {
        attach(nd, c, nullptr, nullptr);
      }
    }
  }
  void assign_reusing(const __ftl_otable& o) {
    if (this == &o) return;
    spares old{head};
    if (n) {
      wipe();
      head = tail = nullptr;
      n = 0;
    }
    if (o.n) reserve((unsigned long)o.n);
    for (Node* s = o.head; s; s = s->next) {
      const bool same = M && tail && __eq(tail->kv.first, s->kv.first);
      Node* nd = old.p;
      if (nd) {
        old.p = nd->next;
        nd->kv.~pair();
      } else {
        nd = (Node*)__ftl_node_make<Node>();
      }
      __ftl_node_guard sg{(char*)nd, __ftl_node_bytes<Node>};
      new ((void*)&nd->kv) pair<K, V>(static_cast<const pair<K, V>&>(s->kv));
      sg.p = nullptr;
      unsigned long long c = o.codeOf(s);
      if constexpr (M) {
        if constexpr (cache) nd->code = c;
        linkBefore(nd, c, nullptr, same);
      } else {
        attach(nd, c, nullptr, nullptr);
      }
    }
  }
  ~__ftl_otable() {
    freeNodes();
    if (nb != 2) __ftl_chunks_free(b);
  }

  unsigned long bucket_count() const { return nb == 2 ? tiny : nb; }
  unsigned long bucket(const K& k) const { return (unsigned long)(code(k) >> (nb == 2 ? 62 : sh)); }
  unsigned long bucket_size(unsigned long i) const {
    unsigned long cnt = 0;
    for (Node* p = localFirst(i); p; p = localNext(p, i)) cnt++;
    return cnt;
  }
  // The first of a group in bucket i that comes, in probe order, after the group of `after` (or the first of all).
  Node* __leader_in(unsigned long i, const Node* after) const {
    unsigned long long mask = (nb >> 2) - 1, at = i >> 2;
    for (unsigned long long step = 1; step <= mask + 1; at = (at + step++) & mask) {
      const __ftl_uchunk& k = b[at];
      const unsigned char* tag = (const unsigned char*)&k.tags;
      for (int j = 0; j < 7; ++j) {
        if (!tag[j]) continue;
        Node* p = (Node*)k.slot[j];
        if (codeOf(p) >> sh != i) continue;
        if (!after) return p;
        if (p == after) after = nullptr;
      }
      if (!tag[7]) break;
    }
    return nullptr;
  }
  Node* __tiny_from(Node* p, unsigned long i) const {
    while (p && codeOf(p) >> 62 != i) p = p->next;
    return p;
  }
  Node* localFirst(unsigned long i) const {
    if (i >= bucket_count()) return nullptr;
    return nb == 2 ? __tiny_from(head, i) : __leader_in(i, nullptr);
  }
  Node* localNext(Node* p, unsigned long i) const {
    if (nb == 2) return __tiny_from(p->next, i);
    if (M && p->next && __follows(p->next)) return p->next;
    while (__follows(p)) p = __prev(p);
    return __leader_in(i, p);
  }
  void rehash_req(unsigned long cnt) {
    if (nb == 2 && cnt <= tiny && n <= tiny && !ls) return;
    __cap(cnt, 0);
    unsigned long c = 16;
    while (c < cnt || c < (unsigned long)n << ls) c <<= 1;
    if (c != nb) reindex(c);
  }
};
