// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

module;

#include <cerrno>
#include <climits>
#include <csetjmp>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#if ((defined(__x86_64__)))
#include <emmintrin.h>
#endif
#include <fcntl.h>
#include <setjmp.h>
#include <sys/stat.h>
#include <unistd.h>
#include "config.h"
#include "lex/keywords.h"
#include "plugin/macros.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

module ftlc.driver;

import std.compat;

extern "C++" {


long read_or_fail(int fd, char* to, usize n, const char* path) {
    for (;;) {
        long k = read(fd, to, n);
        if (k >= 0) return k;
        if (errno != EINTR) Ftl::fatal("cannot read '%s': %s", path, std::strerror(errno));
    }
}

[[gnu::noinline]] void read_rest(int fd, String& s, long size, const char* path) {
    char buf[65536];
    for (long k; (size <= 0 || s.size() < usize(size)) && (k = read_or_fail(fd, buf, sizeof buf, path)) > 0;) {
        s.append(buf, usize(k));
        if (s.size() > (usize{1} << 31)) Ftl::fatal("'%s' is larger than 2 GiB", path);
    }
}

String read_file(const char* path) {
    bool std_in = path[0] == '-' && !path[1];
    int fd = std_in ? 0 : open(path, O_RDONLY);
    if (fd < 0) Ftl::fatal("cannot open '%s': %s", path, std::strerror(errno));
    struct stat st;
    bool stat_ok = fstat(fd, &st) == 0;
    if (!std_in && stat_ok && S_ISDIR(st.st_mode)) Ftl::fatal("'%s' is a directory", path);
    String s;
    long start = std_in ? lseek(fd, 0, SEEK_CUR) : 0;
    long size = stat_ok && S_ISREG(st.st_mode) && start >= 0 ? st.st_size - start : -1;
    usize n = 0;
    if (size > 0) {
        usize want = usize(size);
        s.reserve(want);
        Ftl::prefault(s.data(), want);
        s.resize_and_overwrite(want, [](char*, usize m) { return m; });
        constexpr usize block = usize{1} << 20;
        if (!std_in && want >= 4 * block && Ftl::jobs() > 1) {
            usize nb = (want + block - 1) / block;
            Vec<u32> order = Ftl::iota_order(nb);
            Atomic<bool> short_read{false};
            Ftl::parallel_for(order, want / 8 * Ftl::work_ns, [&](u32 k) {
                usize o = usize{k} * block, e = min(want, o + block);
                for (long r; o < e && (r = pread(fd, s.data() + o, e - o, static_cast<off_t>(o))) > 0;)
                    o += usize(r);
                if (o < e) short_read = true;
            });
            if (!short_read) n = want;
            lseek(fd, static_cast<off_t>(n), SEEK_SET);
        }
        for (long k; n < s.size() && (k = read_or_fail(fd, s.data() + n, s.size() - n, path)) > 0;) n += usize(k);
        s.resize(n);
    }
    if (size <= 0 || s.size() < usize(size)) read_rest(fd, s, size, path);
    if (!std_in) close(fd);
    if (std_in) Ftl::Track::uncacheable("the input is standard input");
    else Ftl::Track::read(path, s);
    return s;
}

usize bom_size(const char* p, usize n) {
    return n >= 3 && u8(p[0]) == 0xEF && u8(p[1]) == 0xBB && u8(p[2]) == 0xBF
        ? 3
        : 0;
}

String read_source(const char* path) {
    String s = read_file(path);
    if (usize b = bom_size(s.data(), s.size())) s.erase(0, b);
    if (s.size() >= 2 && s[0] == '#' && s[1] == '!')
        for (usize i = 0; i < s.size() && s[i] != '\n'; ++i) s[i] = ' ';
    return s;
}

StringView read_included_file(const char* path, String& owned) {
    if (int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC); fd >= 0) {
        struct stat st;
        bool known = fstat(fd, &st) == 0;
        if (known && !S_ISREG(st.st_mode) && !S_ISCHR(st.st_mode)) {
            close(fd);
            Ftl::fatal("cannot include '%s': not a regular file", path);
        }
        if (known && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < (1 << 20)) {
            usize want = usize(st.st_size), n = 0;
            char* buf = static_cast<char*>(Ftl::arena().alloc(want, 1));
            for (long k; n < want && (k = read(fd, buf + n, want - n)) > 0;) n += usize(k);
            close(fd);
            if (n == want) {
                Ftl::Track::read(path, StringView(buf, n));
                usize b = bom_size(buf, n);
                return StringView(buf + b, n - b);
            }
        } else {
            close(fd);
        }
    }
    owned = read_source(path);
    return owned;
}

String (*included_text_filter)(StringView) = nullptr;
StringView read_included(const char* path, String& owned) {
    StringView s = read_included_file(path, owned);
    if (included_text_filter) owned = included_text_filter(s), s = owned;
    return s;
}

String canonical_path(const String& path) {
    String s = Ftl::real_path(path.c_str());
    if (s.empty()) {
        Ftl::Track::canon(path, "-");
        return path;
    }
    Ftl::Track::canon(path, s);
    return s;
}

String file_id(const String& path) {
    Ftl::Track::probe(path);
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) return "";
    return std::to_string(st.st_dev) + ':' + std::to_string(st.st_ino);
}
bool file_exists(const String& path) { return !file_id(path).empty(); }

}  // extern "C++"
