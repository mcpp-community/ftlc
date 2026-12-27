// C++ modules as the driver sees them: the module a file declares and what it imports, the order
// those imports put units in, and the module mapper that names compiled interfaces.
//
// A compiled interface (a BMI) is the unit record ftlc -c writes into an object: FTLC compiles
// every unit of a program together when it links, so importing a module is parsing its interface
// unit again, before the importer.

export module ftlc.driver:modules;

import std.compat;
import ftlc.base;

export extern "C++" {

namespace Ftl {

struct ModuleDecls {
    String name;            // "m" or "m:part"; empty outside a module unit
    bool exported = false;  // `export module`
    Vec<String> imports;    // full names; an implementation unit imports its primary interface

    // Other units can import this one: a primary interface unit or a partition.
    bool importable() const { return !name.empty() && (exported || name.find(':') != String::npos); }
};

// `import std;` is FTLC's own: it needs no interface unit.
inline bool is_std_module(StringView name) { return name == "std" || name == "std.compat"; }

// The text with comments and the contents of string and character literals blanked.
inline String blank_non_code(StringView s) {
    String out(s);
    usize n = s.size();
    auto blank = [&](usize from, usize to) {
        for (usize k = from; k < min(to, n); ++k)
            if (out[k] != '\n') out[k] = ' ';
    };
    auto ident = [&](usize k) { return is_ident_char(s[k]); };
    // A ' after u, U, L or u8 opens a literal; after any other letter or digit it separates digits.
    auto separator = [&](usize i) {
        if (i == 0 || !ident(i - 1)) return false;
        usize b = i;
        while (b > 0 && ident(b - 1)) --b;
        StringView word = s.substr(b, i - b);
        return word != "u" && word != "U" && word != "L" && word != "u8";
    };
    for (usize i = 0; i < n;) {
        char c = s[i];
        if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            usize e = i + 2;
            while (e < n && !(s[e] == '\n' && s[e - 1] != '\\')) ++e;
            blank(i, e), i = e;
        } else if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            usize e = s.find("*/", i + 2);
            e = e == StringView::npos ? n : e + 2;
            blank(i, e), i = e;
        } else if (c == '"' && i > 0 && s[i - 1] == 'R') {
            usize open = s.find('(', i + 1);
            if (open == StringView::npos) break;
            String close = ")" + String(s.substr(i + 1, open - i - 1)) + "\"";
            usize e = s.find(close, open + 1);
            e = e == StringView::npos ? n : e + close.size();
            blank(i + 1, e - 1), i = e;
        } else if (c == '"' || (c == '\'' && !separator(i))) {
            usize e = i + 1;
            while (e < n && s[e] != c && s[e] != '\n') e += s[e] == '\\' ? 2 : 1;
            blank(i + 1, e), i = e + 1;
        } else ++i;
    }
    return out;
}

// The module declarations of a source file. Conditional directives are not evaluated unless the
// text is already preprocessed; the parser checks the declarations it really reaches.
inline ModuleDecls scan_module_decls(StringView src) {
    ModuleDecls r;
    if (!src.contains("module") && !src.contains("import")) return r;
    String code = blank_non_code(src);
    StringView c = code;
    auto space = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; };
    for (usize line = 0; line < c.size();) {
        usize i = line;
        line = min(c.find('\n', line), c.size() - 1) + 1;
        auto word = [&](StringView w) {
            usize k = i;
            while (k < c.size() && space(c[k])) ++k;
            if (c.substr(k, w.size()) != w || (k + w.size() < c.size() && is_ident_char(c[k + w.size()]))) return false;
            i = k + w.size();
            return true;
        };
        // A declaration starts on its line: looking further for every line of a long blanked
        // literal would be quadratic.
        while (i < c.size() && (c[i] == ' ' || c[i] == '\t')) ++i;
        if (i >= c.size() || (c[i] != 'e' && c[i] != 'm' && c[i] != 'i')) continue;
        bool exported = word("export"), is_module = word("module");
        if (!is_module && !word("import")) continue;
        String name;
        usize e = i;
        for (; e < c.size() && (is_ident_char(c[e]) || c[e] == '.' || c[e] == ':' || space(c[e])); ++e)
            if (!space(c[e])) name += c[e];
        // `module;`, `module :private;` and header units declare nothing here.
        if (e >= c.size() || (c[e] != ';' && c[e] != '[') || name.empty()) continue;
        if (is_module) {
            if (name[0] != ':') r.name = name, r.exported = exported;
        } else {
            if (name[0] == ':') name = r.name.substr(0, r.name.find(':')) + name;
            r.imports.push_back(name);
        }
    }
    if (!r.name.empty() && !r.importable()) r.imports.insert(r.imports.begin(), r.name);
    return r;
}

// `import std;` and `import std.compat;` export no macros. A unit that imports one of them and has no #include of
// its own sees none of the library's: not its macros, its constants or errno.
inline bool sees_no_library_macros(StringView src) {
    if (!any_of(scan_module_decls(src).imports, [](const String& m) { return is_std_module(m); })) return false;
    String code = blank_non_code(src);
    for (usize i = code.find('#'); i != String::npos; i = code.find('#', i + 1)) {
        usize k = code.find_first_not_of(" \t", i + 1);
        if (k != String::npos && StringView(code).substr(k).starts_with("include")) return false;
    }
    return true;
}

// -fmodule-mapper=FILE, as GCC reads it: `$root DIR` and `NAME PATH` lines. A module the file
// does not name is DIR/NAME.gcm, with ':' written '-'.
struct ModuleMapper {
    String root = "gcm.cache";
    UnorderedMap<String, String> paths;

    void read(StringView text) {
        for (usize a = 0, b; a < text.size(); a = b + 1) {
            b = min(text.find('\n', a), text.size());
            StringView line = text.substr(a, b - a);
            usize sp = line.find(' ');
            if (sp == StringView::npos) continue;
            StringView key = line.substr(0, sp), value = line.substr(sp + 1);
            while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.remove_suffix(1);
            if (key == "$root") root = String(value);
            else paths[String(key)] = String(value);
        }
    }

    String path(const String& module) const {
        String p;
        if (auto it = paths.find(module); it != paths.end()) p = it->second;
        else {
            p = module + ".gcm";
            for (char& ch : p)
                if (ch == ':') ch = '-';
        }
        return p.starts_with('/') ? p : root + "/" + p;
    }
};

}  // namespace Ftl

}  // extern "C++"
