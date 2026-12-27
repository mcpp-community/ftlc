// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// The module declarations the parser reads: `module`, `import` and `export`.
module ftlc.front;

import std.compat;
import ftlc.sys;

extern "C++" {

namespace Ftl {

// A module or import declaration, or `export`. Without -fmodules only `import std;` is taken.
// With it, FTLC still parses a program's units together, in the order their imports need: what an
// interface unit declares stays visible to the units after it. Export visibility and module
// linkage are not enforced, so code GCC would reject for using an unexported name is accepted.
bool Parser::module_decl() {
    bool exp = is_ident(sym_export_);
    usize at = exp ? 1 : 0;
    bool mod = is_ident(sym_module_, at), imp = is_ident(sym_import_kw_, at);
    if (!exp && !mod && !imp) return false;
    if (!exp && lookup(peek().sym)) return false;
    Tok k = peek(at + 1).kind;
    if (imp && k == Tok::Ident && peek(at + 1).sym == S_std) {
        usize n = at + (peek(at + 2).kind == Tok::Dot && is_ident(sym_compat_, at + 3) ? 4 : 2);
        if (peek(n).kind == Tok::Semi) {
            pos_ += n + 1;
            return true;
        }
    }
    bool name_next = k == Tok::Ident || k == Tok::Colon;
    if (!exp && (imp ? !name_next && k != Tok::Lt && k != Tok::StrLit : !name_next && k != Tok::Semi)) return false;
    if (!lex_options.modules || (imp && (k == Tok::Lt || k == Tok::StrLit)))
        fatal_unsupported(peek().loc(), Unsupported::modules);
    SrcLoc loc = peek().loc();
    if (!mod && !imp) {
        next();
        if (!accept(Tok::LBrace)) return true;  // the declaration that follows is exported
        while (!accept(Tok::RBrace)) {
            if (is(Tok::Eof)) fatal(loc, "unterminated export block");
            top_level();
        }
        return true;
    }
    pos_ += at + 1;
    if (mod && accept(Tok::Semi)) return true;  // the global module fragment
    if (mod && is(Tok::Colon) && is_ident(S_private, 1)) {
        pos_ += 2;
        expect(Tok::Semi);
        return true;
    }
    String name;
    while (is(Tok::Ident) || is(Tok::Dot) || is(Tok::Colon)) {
        Tok part = peek().kind;
        u32 sym = next().sym;
        if (part == Tok::Ident) name += interner().name(sym);
        else name += part == Tok::Dot ? '.' : ':';
    }
    expect(Tok::Semi);
    if (mod) declare_module(name, exp, loc);
    else {
        if (name.starts_with(':')) name = module_state_.name + name;
        if (!module_state_.importable.contains(name))
            unknown_module(name, loc, "is not declared by any unit before this one: add its interface unit");
    }
    return true;
}

void Parser::declare_module(const String& name, bool exported, SrcLoc loc) {
    module_state_.name = name.substr(0, name.find(':'));
    if (exported || name.find(':') != String::npos) {
        if (!module_state_.importable.insert(name).second) fatal(loc, "module '{}' is declared by two units", name);
        module_state_.exports = true, module_state_.pos = pos_;
    } else if (!module_state_.importable.contains(name))
        unknown_module(name, loc, "has no interface unit before this one");
}

void Parser::unknown_module(const String& name, SrcLoc loc, const char* why) {
    if (auto* missing = parse_setup.missing_interfaces)
        if (auto it = missing->find(name); it != missing->end())
            fatal(loc, "module '{}' has no compiled interface '{}': compile its interface unit first", name, it->second);
    fatal(loc, "module '{}' {}", name, why);
}

}  // namespace Ftl

}  // extern "C++"
