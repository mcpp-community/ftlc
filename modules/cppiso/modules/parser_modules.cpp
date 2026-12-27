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
            usize start = pos_;
            SrcLoc loc = peek().loc();
            if (exp) check_export(loc);
            pos_ += n + 1;
            check_import_place(start, loc);
            return true;
        }
    }
    bool name_next = k == Tok::Ident || k == Tok::Colon;
    if (!exp && (imp ? !name_next && k != Tok::Lt && k != Tok::StrLit : !name_next && k != Tok::Semi)) return false;
    if (!lex_options.modules || (imp && (k == Tok::Lt || k == Tok::StrLit)))
        fatal_unsupported(peek().loc(), Unsupported::modules);
    SrcLoc loc = peek().loc();
    usize start = pos_;
    if (exp && !mod) check_export(loc);
    if (!mod && !imp) {
        next();
        Override exported(module_state_.exporting, true);
        if (!accept(Tok::LBrace)) {
            top_level();
            return true;
        }
        while (!accept(Tok::RBrace)) {
            if (is(Tok::Eof)) fatal(loc, "unterminated export block");
            top_level();
        }
        return true;
    }
    if (cur_ns_) fatal(loc, "{} can only appear at global scope", mod ? "a module declaration" : "an import");
    pos_ += at + 1;
    if (mod && is(Tok::Semi)) {  // the global module fragment
        check_first_declaration(start, loc);
        module_state_.fragment = ++pos_;
        return true;
    }
    if (mod && is(Tok::Colon) && is_ident(S_private, 1)) {
        pos_ += 2;
        expect(Tok::Semi);
        return true;
    }
    String name;
    while (is(Tok::Ident) || is(Tok::Dot) || is(Tok::Colon)) {
        Tok part = peek().kind;
        u32 sym = next().sym;
        if (mod && part == Tok::Ident && (sym == sym_module_ || sym == sym_import_kw_))
            fatal(loc, "'{}' cannot be part of a module name", interner().name(sym));
        if (part == Tok::Ident) name += interner().name(sym);
        else name += part == Tok::Dot ? '.' : ':';
    }
    expect(Tok::Semi);
    if (mod) {
        if (!module_state_.name.empty()) fatal(loc, "a translation unit has one module declaration");
        if (module_state_.fragment <= unit_begin()) check_first_declaration(start, loc);
        declare_module(name, exp, loc);
    } else {
        check_import_place(start, loc);
        if (usize colon = name.find(':'); colon != String::npos) {
            if (colon) fatal(loc, "a partition is imported as '{}', in its own module only", name.substr(colon));
            if (module_state_.name.empty()) fatal(loc, "a partition can only be imported in a unit of its module");
            name = module_state_.name + name;
        }
        if (!module_state_.name.empty() && name == module_state_.declared)
            fatal(loc, "module unit '{}' cannot import itself", name);
        if (exp && module_state_.internal_partitions.contains(name))
            fatal(loc, "'{}' is an implementation partition: it cannot be exported", name);
        if (!module_state_.importable.contains(name))
            unknown_module(name, loc, "is not declared by any unit before this one: add its interface unit");
        if (ModuleNames* record = module_record()) record->imports.push_back({name, exp});
        import_module(name);
    }
    return true;
}

void Parser::declare_module(const String& name, bool exported, SrcLoc loc) {
    module_state_.declared = name, module_state_.interface_unit = exported, module_state_.preamble = pos_;
    module_state_.name = name.substr(0, name.find(':'));
    if (!exported && name.find(':') != String::npos) module_state_.internal_partitions.insert(name);
    if (exported || name.find(':') != String::npos) {
        if (!module_state_.importable.insert(name).second) fatal(loc, "module '{}' is declared by two units", name);
        module_state_.exports = true, module_state_.pos = pos_, module_state_.unit = name;
    } else if (!module_state_.importable.contains(name))
        unknown_module(name, loc, "has no interface unit before this one");
    else import_module(name);  // an implementation unit imports its primary interface
}

// [module.import]: importing a unit imports what it exports by `export import`, and within its module all it imports.
// The records that reaches from `name`, within the module `within`, and whether each is of that module; with
// `from_inside`, `name` is the unit that looks, so all it imports counts.
Vec<Pair<const Parser::ModuleNames*, bool>> Parser::module_closure(const String& name, StringView within,
                                                                  bool from_inside, UnorderedSet<String>& seen) {
    Vec<Pair<const ModuleNames*, bool>> reached;
    Vec<String> todo{name};
    while (!todo.empty()) {
        String unit = std::move(todo.back());
        todo.pop_back();
        if (!seen.insert(unit).second) continue;
        auto found = module_names_.find(unit);
        if (found == module_names_.end()) continue;
        const bool same = StringView(unit).substr(0, unit.find(':')) == within;
        for (const auto& [imported, exported] : found->second.imports)
            if (same || exported || (from_inside && unit == name)) todo.push_back(imported);
        reached.push_back({&found->second, same});
    }
    return reached;
}

void Parser::import_module(const String& name) {
    for (auto [m, same] : module_closure(name, module_state_.name, false, imported_modules_)) {
        for (const ModuleName& n : m->names)
            if (same || n.exported) import_name(n);
        for (const ModuleTag& t : m->tags)
            if ((same || t.exported) && tags_.try_emplace(t.key, t.type).second)
                imported_.insert(t.type), tu_tags_.push_back({t.key, t.type});
    }
    note_lookup_change();
}

void Parser::InModule::enter(usize at) {
    const ModuleSpan* span = nullptr;  // none for the current unit
    if (at < p.tu_start_) {
        auto after = std::upper_bound(p.module_spans_.begin(), p.module_spans_.end(), at,
                                      [](usize k, const ModuleSpan& s) { return k < s.begin; });
        if (after == p.module_spans_.begin() || at >= (after - 1)->end) return;  // no module unit: the view stays
        span = &*(after - 1);
    }
    if ((span ? span->unit : String()) == p.context_unit_) return;
    if (p.module_view_) p.module_view_->flip(false);
    below = std::exchange(p.module_view_, nullptr);
    outer = std::exchange(p.context_unit_, span ? span->unit : String());
    switched = true;
    p.note_lookup_change();
    if (!span) return;

    UnitView& view = p.view_of(span->unit);
    for (u32 sym : view.differ) {
        auto& st = p.table_[sym];
        saved.push_back({sym, st});
        erase_if(st, [&](const Entry& e) { return e.depth == 0 && p.here_.contains(e.p); });
        for (const ModuleName* n : view.names.find(sym)->second) {
            if (!declares_function(n->entry)) {
                push_name(st, n->entry);
                continue;
            }
            Func* f = static_cast<Func*>(n->entry.p);
            auto overloads = std::ranges::find_if(st, [&](const Entry& e) {
                return e.depth == 0 && e.ns == f->ns && e.kind == EntryKind::Func;
            });
            if (overloads == st.end()) {
                st.push_back(n->entry);
                st.back().ns = f->ns;
                continue;
            }
            Func* last = static_cast<Func*>(overloads->p);
            while (last != f && last->next_overload) last = last->next_overload;
            if (last == f) continue;
            links.push_back({last, std::exchange(last->next_overload, f)});
            links.push_back({f, std::exchange(f->next_overload, nullptr)});
        }
    }
    p.module_view_ = this;
    p.note_lookup_change();
}

// Only where the two views differ is anything exchanged, so what is shared costs nothing each time.
Parser::UnitView& Parser::view_of(const String& unit) {
    for (; here_locals_ < tu_local_.size(); ++here_locals_) here_.insert(tu_local_[here_locals_].second);
    for (; here_funcs_ < tu_main_funcs_.size(); ++here_funcs_) here_.insert(tu_main_funcs_[here_funcs_].second);
    UnitView& v = unit_views_[unit];
    if (!v.built) {
        UnorderedSet<String> seen;
        const StringView within = StringView(unit).substr(0, unit.find(':'));
        for (auto [m, same] : module_closure(unit, within, true, seen))
            for (const ModuleName& n : m->names)
                if (same || n.exported) v.names[n.sym].push_back(&n);
        v.built = true;
    }
    auto list = [&](u32 sym) {
        if (v.listed.insert(sym).second) v.differ.push_back(sym);
    };
    if (!v.scanned) {
        for (const auto& [sym, names] : v.names)
            if (view_differs(sym, names)) list(sym);
        v.scanned = true;
    } else {
        for (usize i = v.locals; i < tu_local_.size(); ++i)
            if (v.names.contains(tu_local_[i].first)) list(tu_local_[i].first);
        for (usize i = v.funcs; i < tu_main_funcs_.size(); ++i)
            if (v.names.contains(tu_main_funcs_[i].first)) list(tu_main_funcs_[i].first);
    }
    v.locals = tu_local_.size(), v.funcs = tu_main_funcs_.size();
    return v;
}

bool Parser::view_differs(u32 sym, const Vec<const ModuleName*>& names) const {
    static const Vec<Entry> none;
    const Vec<Entry>& st = sym < table_.size() ? table_[sym] : none;
    auto holds = [](const Entry& e, const void* p) {
        if (e.p == p) return true;
        if (e.kind == EntryKind::Func)
            for (const Func* f = static_cast<const Func*>(e.p); f; f = f->next_overload)
                if (f == p) return true;
        return false;
    };
    // Something of the view that the table lacks, or a declaration of the current unit that the view lacks.
    for (const ModuleName* n : names) {
        const u32 ns = declares_function(n->entry) ? static_cast<Func*>(n->entry.p)->ns : n->entry.ns;
        if (!any_of(st, [&](const Entry& e) { return e.depth == 0 && e.ns == ns && holds(e, n->entry.p); })) return true;
    }
    for (const Entry& e : st) {
        if (e.depth != 0 || !here_.contains(e.p)) continue;
        auto in_view = [&](const void* p) {
            return any_of(names, [&](const ModuleName* n) { return n->entry.p == p; });
        };
        if (!in_view(e.p)) return true;
        if (e.kind == EntryKind::Func)
            for (const Func* f = static_cast<const Func*>(e.p)->next_overload; f; f = f->next_overload)
                if (!in_view(f)) return true;
    }
    return false;
}

void Parser::InModule::flip(bool on) {
    for (auto& [sym, entries] : saved) std::swap(p.table_[sym], entries);
    if (on)
        for (auto& [f, next] : links) std::swap(f->next_overload, next);
    else
        for (usize i = links.size(); i--;) std::swap(links[i].first->next_overload, links[i].second);
}

void Parser::InModule::leave() {
    if (p.module_view_ == this) flip(false);
    p.module_view_ = below;
    if (below) below->flip(true);
    p.context_unit_ = std::move(outer);
    p.note_lookup_change();
}

// [module.interface]: an exported using-declaration names only entities that other translation units may name.
void Parser::check_exported_using(const Entry& e, u32 name, SrcLoc loc) {
    auto external = [&](const void* p) { return !owner_of(p) || exported_.contains(p); };
    bool ok = e.kind == EntryKind::Namespace || external(e.p);
    if (e.kind == EntryKind::Func)
        for (const Func* f = static_cast<const Func*>(e.p); f && ok; f = f->next_overload)
            ok = f->runtime || (!(f->attrs & FnAttr::Internal) && external(f));
    if (!ok)
        fatal(loc, "cannot export '{}' by a using-declaration: it does not have external linkage", interner().name(name));
}

// The name goes into the table as if declared here, and on the lists that empty it again at the end of the unit.
void Parser::import_name(const ModuleName& n) {
    auto& st = table_[n.sym];
    Entry e = n.entry;  // with its place in the declaration order, which deferred parsing compares with
    if (!declares_function(e)) {
        if (any_of(st, [&](const Entry& x) { return x.depth == 0 && x.ns == e.ns && x.p == e.p; })) return;
        imported_names_.insert(name_key(n.sym, e));
        // Removed at the end of the unit by namespace and entity: a using-declaration may name the same entity.
        unit_undo_.push_back({UnitEdit::Entry, n.sym, e.p, e.ns});
        here_.insert(e.p);
        push_name(st, e);
        return;
    }
    Func* f = static_cast<Func*>(e.p);
    imported_names_.insert(name_key(n.sym, e));
    for (usize i = st.size(); i-- > 0;) {
        if (st[i].depth != 0 || st[i].ns != f->ns || st[i].kind != EntryKind::Func) continue;
        Func* last = static_cast<Func*>(st[i].p);
        while (last != f && last->next_overload) last = last->next_overload;
        if (last == f) return;
        imported_.insert(f);
        tu_main_funcs_.push_back({n.sym, f});
        last->next_overload = f;
        return;
    }
    imported_.insert(f);
    tu_main_funcs_.push_back({n.sym, f});
    st.push_back(e);
}

usize Parser::unit_begin() const { return max(tu_start_, user_start_); }

// [module.unit]: only preprocessing comes before `module;`, or before a module declaration without one. Tokens
// of included files, such as -include's, do not count.
void Parser::check_first_declaration(usize at, SrcLoc loc) {
    for (usize i = unit_begin(); i < at; ++i) {
        SrcLoc t = toks_[i].loc();
        const char* file = input_path;
        u32 line;
        if (!tu_main_lines_) map_line(t.line, &file, &line, false);  // one unit: the input file is its own
        if (tu_main_lines_ ? in_tu_main(t) : std::strcmp(file, input_path) == 0)
            fatal(loc, "a module declaration must come first, or end a global module fragment");
    }
}

// [module.import]: in a module unit the imports precede every other declaration. `at` is where this one starts.
void Parser::check_import_place(usize at, SrcLoc loc) {
    if (module_state_.name.empty()) return;
    if (at != module_state_.preamble) fatal(loc, "an import must precede the other declarations of its module unit");
    module_state_.preamble = pos_;
}

// [module.interface]: `export` belongs to the purview of an interface unit, outside unnamed namespaces.
void Parser::check_export(SrcLoc loc) {
    if (module_state_.name.empty()) fatal(loc, "'export' outside a module unit");
    if (!module_state_.interface_unit)
        fatal(loc, "'export' in a module implementation unit: only an interface unit exports");
    if (module_state_.exporting) fatal(loc, "'export' inside an exported declaration");
    for (u32 n = cur_ns_; n; n = nss_[n].parent)
        if (!nss_[n].sym) fatal(loc, "'export' in an unnamed namespace");
}

// What is exported cannot have internal linkage: looks at the declaration that starts here, itself or inside an
// exported block or namespace.
void Parser::check_exported() {
    usize i = pos_ + (is(Tok::KwInline) && peek(1).kind == Tok::KwNamespace);
    if (toks_[i].kind == Tok::KwNamespace && toks_[i + 1].kind == Tok::LBrace)
        fatal(peek().loc(), "an unnamed namespace cannot be exported");
    // Its specifiers, up to what follows the name it declares; template parameter lists are skipped.
    for (int angles = 0;; ++i) {
        Tok t = toks_[i].kind;
        if (t == Tok::Eof || t == Tok::Semi || t == Tok::LBrace) return;
        if (t == Tok::Lt) ++angles;
        else if (t == Tok::Gt) --angles;
        else if (t == Tok::Shr) angles -= 2;
        if (angles > 0) continue;
        if (t == Tok::LParen || t == Tok::Assign) return;
        if (t == Tok::KwStatic)
            fatal(toks_[i].loc(), "an entity with internal linkage cannot be exported: remove 'static'");
    }
}

void Parser::unknown_module(const String& name, SrcLoc loc, const char* why) {
    if (auto* missing = parse_setup.missing_interfaces)
        if (auto it = missing->find(name); it != missing->end())
            fatal(loc, "module '{}' has no compiled interface '{}': compile its interface unit first", name, it->second);
    fatal(loc, "module '{}' {}", name, why);
}

}  // namespace Ftl

}  // extern "C++"
