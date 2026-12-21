// Cppify — LL(1), LR(0), SLR(1), LALR(1) and canonical LR(1) parsing tables
// over Bison's grammar (see include/table_parsers.h)
#include "table_parsers.h"
#include "bison_frontend.h"
#include "grammar_tables.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace minic {
namespace {

// A set of terminals (the grammar has under 256).
struct TSet {
    std::array<uint64_t, 4> w{};
    void set(int t) { w[static_cast<size_t>(t) >> 6] |= 1ULL << (t & 63); }
    bool has(int t) const { return (w[static_cast<size_t>(t) >> 6] >> (t & 63)) & 1ULL; }
    bool addAll(const TSet& o) {
        bool changed = false;
        for (size_t i = 0; i < 4; ++i) {
            uint64_t n = w[i] | o.w[i];
            changed |= n != w[i];
            w[i] = n;
        }
        return changed;
    }
    bool operator<(const TSet& o) const { return w < o.w; }
    bool operator==(const TSet& o) const { return w == o.w; }
};

struct Rule {
    int lhs = 0;
    std::vector<int> rhs;
    int prec = 0;   // precedence level, 0 for none
};

struct Grammar {
    std::vector<std::string> names;   // terminals [0, nTerm), then nonterminals
    int nTerm = 0;
    std::unordered_map<std::string, int> id;
    std::vector<Rule> rules;          // rules[0] is $accept -> program $end
    std::vector<std::vector<int>> rulesOf;
    std::vector<int> tprec;
    std::vector<std::string> tassoc;
    std::vector<bool> nullable;
    std::vector<TSet> first, follow;
    int endTok = 0, start = 0;

    bool term(int s) const { return s < nTerm; }
    std::string ruleText(int r) const {
        std::string s = names[static_cast<size_t>(rules[static_cast<size_t>(r)].lhs)] + ":";
        if (rules[static_cast<size_t>(r)].rhs.empty()) return s + " %empty";
        for (int x : rules[static_cast<size_t>(r)].rhs) s += " " + names[static_cast<size_t>(x)];
        return s;
    }
};

void computeSets(Grammar& g) {
    size_t n = g.names.size();
    g.nullable.assign(n, false);
    g.first.assign(n, TSet{});
    g.follow.assign(n, TSet{});
    for (int t = 0; t < g.nTerm; ++t) g.first[static_cast<size_t>(t)].set(t);
    bool changed = true;
    while (changed) {
        changed = false;
        for (const Rule& r : g.rules) {
            bool allNullable = true;
            for (int s : r.rhs) {
                changed |= g.first[static_cast<size_t>(r.lhs)].addAll(g.first[static_cast<size_t>(s)]);
                if (!g.nullable[static_cast<size_t>(s)]) { allNullable = false; break; }
            }
            if (allNullable && !g.nullable[static_cast<size_t>(r.lhs)]) { g.nullable[static_cast<size_t>(r.lhs)] = true; changed = true; }
        }
    }
    changed = true;
    while (changed) {
        changed = false;
        for (const Rule& r : g.rules)
            for (size_t i = 0; i < r.rhs.size(); ++i) {
                int b = r.rhs[i];
                if (g.term(b)) continue;
                bool restNullable = true;
                for (size_t j = i + 1; j < r.rhs.size(); ++j) {
                    changed |= g.follow[static_cast<size_t>(b)].addAll(g.first[static_cast<size_t>(r.rhs[j])]);
                    if (!g.nullable[static_cast<size_t>(r.rhs[j])]) { restNullable = false; break; }
                }
                if (restNullable) changed |= g.follow[static_cast<size_t>(b)].addAll(g.follow[static_cast<size_t>(r.lhs)]);
            }
    }
}

Grammar build(const std::vector<GrammarRule>& rules) {
    const BisonGrammar& bg = bisonGrammar();
    Grammar g;
    std::set<std::string> lhs;
    for (const auto& r : rules) lhs.insert(r.lhs);
    std::vector<std::string> terms{"$end"}, nonterms;
    std::set<std::string> seenT{"$end"}, seenN;
    for (const auto& r : rules) {
        if (seenN.insert(r.lhs).second) nonterms.push_back(r.lhs);
        for (const auto& s : r.rhs)
            if (!lhs.count(s) && seenT.insert(s).second) terms.push_back(s);
    }
    // Every terminal the token feed can produce gets an id, even one no rule uses.
    for (const auto& kv : bg.tokens)
        if (!lhs.count(kv.second) && seenT.insert(kv.second).second) terms.push_back(kv.second);
    for (const std::string* n : {&bg.typedefName, &bg.lexError})
        if (seenT.insert(*n).second) terms.push_back(*n);
    if (terms.size() > 256) throw std::runtime_error("internal error: more than 256 terminals");
    g.nTerm = static_cast<int>(terms.size());
    for (const auto& t : terms) { g.id[t] = static_cast<int>(g.names.size()); g.names.push_back(t); }
    for (const auto& n : nonterms) { g.id[n] = static_cast<int>(g.names.size()); g.names.push_back(n); }
    std::unordered_map<std::string, int> level;
    std::unordered_map<std::string, std::string> assoc;
    for (const auto& p : bg.precedence) { level[p.symbol] = p.level; assoc[p.symbol] = p.assoc; }
    g.tprec.assign(static_cast<size_t>(g.nTerm), 0);
    g.tassoc.assign(static_cast<size_t>(g.nTerm), "");
    for (int t = 0; t < g.nTerm; ++t) {
        auto it = level.find(g.names[static_cast<size_t>(t)]);
        if (it != level.end()) { g.tprec[static_cast<size_t>(t)] = it->second; g.tassoc[static_cast<size_t>(t)] = assoc[it->first]; }
    }
    g.rulesOf.assign(g.names.size(), {});
    for (const auto& r : rules) {
        Rule x;
        x.lhs = g.id.at(r.lhs);
        for (const auto& s : r.rhs) x.rhs.push_back(g.id.at(s));
        if (x.rhs.size() >= 64) throw std::runtime_error("internal error: a rule longer than 63 symbols");
        // Bison's rule precedence: its %prec symbol, else its last terminal's.
        if (!r.prec.empty()) {
            auto it = level.find(r.prec);
            x.prec = it == level.end() ? 0 : it->second;
        } else {
            for (auto it = x.rhs.rbegin(); it != x.rhs.rend(); ++it)
                if (g.term(*it)) { x.prec = g.tprec[static_cast<size_t>(*it)]; break; }
        }
        g.rulesOf[static_cast<size_t>(x.lhs)].push_back(static_cast<int>(g.rules.size()));
        g.rules.push_back(std::move(x));
    }
    g.endTok = g.id.at("$end");
    g.start = g.rules[0].lhs;
    computeSets(g);
    return g;
}

// ---- LR automata ------------------------------------------------------------
//
// An item is rule * 64 + dot. Each state keeps its whole closure; the LR(1)
// and LALR automata keep every closure item's lookahead set too.

struct Automaton {
    std::vector<std::vector<int>> kernels;
    std::vector<std::vector<int>> closures;
    std::vector<std::map<int, int>> go;        // symbol -> state
    std::vector<std::map<int, TSet>> la;       // LR(1), LALR(1): item -> lookaheads
};

int dotOf(int item) { return item % 64; }
int ruleOf(int item) { return item / 64; }

std::vector<int> closure0(const Grammar& g, const std::vector<int>& kernel) {
    std::set<int> s(kernel.begin(), kernel.end());
    std::vector<int> work(kernel);
    while (!work.empty()) {
        int it = work.back();
        work.pop_back();
        const auto& rhs = g.rules[static_cast<size_t>(ruleOf(it))].rhs;
        if (dotOf(it) >= static_cast<int>(rhs.size())) continue;
        int b = rhs[static_cast<size_t>(dotOf(it))];
        if (g.term(b)) continue;
        for (int r : g.rulesOf[static_cast<size_t>(b)])
            if (s.insert(r * 64).second) work.push_back(r * 64);
    }
    return {s.begin(), s.end()};
}

Automaton lr0Automaton(const Grammar& g) {
    Automaton a;
    std::map<std::vector<int>, int> index;
    auto add = [&](const std::vector<int>& k) {
        auto it = index.find(k);
        if (it != index.end()) return it->second;
        int id = static_cast<int>(a.kernels.size());
        index[k] = id;
        a.kernels.push_back(k);
        a.closures.push_back(closure0(g, k));
        a.go.emplace_back();
        return id;
    };
    add({0});
    for (size_t s = 0; s < a.kernels.size(); ++s) {
        std::map<int, std::vector<int>> next;
        std::vector<int> items = a.closures[s];
        for (int it : items) {
            const auto& rhs = g.rules[static_cast<size_t>(ruleOf(it))].rhs;
            if (dotOf(it) < static_cast<int>(rhs.size())) next[rhs[static_cast<size_t>(dotOf(it))]].push_back(it + 1);
        }
        for (auto& [x, k] : next) {
            std::sort(k.begin(), k.end());
            k.erase(std::unique(k.begin(), k.end()), k.end());
            int t = add(k);
            a.go[s][x] = t;
        }
    }
    return a;
}

using Kernel1 = std::vector<std::pair<int, TSet>>;

// [A -> alpha . B beta, L] adds [B -> . gamma, FIRST(beta L)] for every B rule.
std::map<int, TSet> closure1(const Grammar& g, const Kernel1& kernel) {
    std::map<int, TSet> m;
    std::vector<int> work;
    for (const auto& [it, la] : kernel) { m[it].addAll(la); work.push_back(it); }
    while (!work.empty()) {
        int it = work.back();
        work.pop_back();
        const auto& rhs = g.rules[static_cast<size_t>(ruleOf(it))].rhs;
        int d = dotOf(it);
        if (d >= static_cast<int>(rhs.size()) || g.term(rhs[static_cast<size_t>(d)])) continue;
        TSet look;
        bool restNullable = true;
        for (size_t j = static_cast<size_t>(d) + 1; j < rhs.size(); ++j) {
            look.addAll(g.first[static_cast<size_t>(rhs[j])]);
            if (!g.nullable[static_cast<size_t>(rhs[j])]) { restNullable = false; break; }
        }
        if (restNullable) look.addAll(m[it]);
        for (int r : g.rulesOf[static_cast<size_t>(rhs[static_cast<size_t>(d)])]) {
            auto [e, inserted] = m.try_emplace(r * 64);
            if (e->second.addAll(look) || inserted) work.push_back(r * 64);
        }
    }
    return m;
}

Automaton lr1Automaton(const Grammar& g) {
    Automaton a;
    std::map<Kernel1, int> index;
    auto add = [&](const Kernel1& k) {
        auto it = index.find(k);
        if (it != index.end()) return it->second;
        int id = static_cast<int>(a.kernels.size());
        index[k] = id;
        std::vector<int> items;
        for (const auto& p : k) items.push_back(p.first);
        a.kernels.push_back(items);
        a.la.push_back(closure1(g, k));
        std::vector<int> cl;
        for (const auto& p : a.la.back()) cl.push_back(p.first);
        a.closures.push_back(cl);
        a.go.emplace_back();
        return id;
    };
    add({{0, TSet{}}});
    for (size_t s = 0; s < a.kernels.size(); ++s) {
        std::map<int, std::map<int, TSet>> next;
        std::map<int, TSet> items = a.la[s];
        for (const auto& [it, la] : items) {
            const auto& rhs = g.rules[static_cast<size_t>(ruleOf(it))].rhs;
            if (dotOf(it) < static_cast<int>(rhs.size())) next[rhs[static_cast<size_t>(dotOf(it))]][it + 1].addAll(la);
        }
        for (auto& [x, m] : next) {
            Kernel1 k(m.begin(), m.end());
            int t = add(k);
            a.go[s][x] = t;
        }
    }
    return a;
}

// LALR(1): canonical LR(1) states with the same core merged, lookaheads united.
Automaton lalrAutomaton(const Automaton& c) {
    Automaton a;
    std::map<std::vector<int>, int> coreId;
    std::vector<int> of(c.kernels.size());
    for (size_t s = 0; s < c.kernels.size(); ++s) {
        auto it = coreId.find(c.kernels[s]);
        int id;
        if (it == coreId.end()) {
            id = static_cast<int>(a.kernels.size());
            coreId[c.kernels[s]] = id;
            a.kernels.push_back(c.kernels[s]);
            a.closures.push_back(c.closures[s]);
            a.la.emplace_back();
            a.go.emplace_back();
        } else {
            id = it->second;
        }
        of[s] = id;
    }
    for (size_t s = 0; s < c.kernels.size(); ++s) {
        for (const auto& [it, la] : c.la[s]) a.la[static_cast<size_t>(of[s])][it].addAll(la);
        for (const auto& [x, t] : c.go[s]) a.go[static_cast<size_t>(of[s])][x] = of[static_cast<size_t>(t)];
    }
    return a;
}

// ---- tables -------------------------------------------------------------------

struct Act {
    char kind;   // 's' shift, 'r' reduce
    int target;
};

struct Tables {
    std::string method;
    Grammar g;
    bool ll = false;
    // LR
    std::vector<std::map<int, std::vector<Act>>> act;
    std::vector<std::map<int, int>> go;
    std::vector<bool> accepting;
    // LL(1): (nonterminal, terminal) -> production
    std::map<std::pair<int, int>, std::vector<int>> cell;
    ParserReport base;
};

std::string methodName(const std::string& m) {
    if (m == "ll1") return "LL(1)";
    if (m == "lr0") return "LR(0)";
    if (m == "slr") return "SLR(1)";
    if (m == "lalr") return "LALR(1)";
    return "Canonical LR(1)";
}

void lrTables(Tables& t, const Automaton& a) {
    const Grammar& g = t.g;
    size_t n = a.kernels.size();
    t.act.assign(n, {});
    t.go.assign(n, {});
    t.accepting.assign(n, false);
    for (size_t s = 0; s < n; ++s) {
        for (const auto& [x, to] : a.go[s]) {
            if (g.term(x)) t.act[s][x].push_back({'s', to});
            else t.go[s][x] = to;
        }
        for (int it : a.closures[s]) {
            int r = ruleOf(it);
            const Rule& rule = g.rules[static_cast<size_t>(r)];
            if (dotOf(it) != static_cast<int>(rule.rhs.size())) continue;
            if (r == 0) { t.accepting[s] = true; continue; }   // $accept: program $end .
            TSet la;
            if (t.method == "lr0") { for (int x = 0; x < g.nTerm; ++x) la.set(x); }
            else if (t.method == "slr") la = g.follow[static_cast<size_t>(rule.lhs)];
            else la = a.la[s].at(it);
            for (int x = 0; x < g.nTerm; ++x)
                if (la.has(x)) t.act[s][x].push_back({'r', r});
        }
    }
    // Conflicts, settled only as Bison settles them: by precedence.
    for (size_t s = 0; s < n; ++s)
        for (auto& [x, acts] : t.act[s]) {
            if (acts.size() < 2) continue;
            int shift = -1;
            std::vector<int> reds;
            for (const Act& c : acts) {
                if (c.kind == 's') shift = c.target;
                else reds.push_back(c.target);
            }
            std::string where = "state " + std::to_string(s) + ", on " + g.names[static_cast<size_t>(x)] + ": ";
            if (shift >= 0 && reds.size() == 1) {
                int rp = g.rules[static_cast<size_t>(reds[0])].prec, tp = g.tprec[static_cast<size_t>(x)];
                std::string as = g.tassoc[static_cast<size_t>(x)];
                std::string how;
                if (rp && tp) {
                    if (tp > rp || (tp == rp && as == "right")) { acts = {{'s', shift}}; how = "shift"; }
                    else if (rp > tp || (tp == rp && as == "left")) { acts = {{'r', reds[0]}}; how = "reduce"; }
                    else if (tp == rp && as == "nonassoc") { acts.clear(); how = "an error"; }
                }
                if (!how.empty()) {
                    if (t.base.resolved.size() < 20)
                        t.base.resolved.push_back(where + "shift or reduce " + g.ruleText(reds[0]) + ", settled by precedence as " + how);
                    continue;
                }
            }
            ++t.base.conflictCount;
            if (t.base.conflicts.size() < 40) {
                std::string d = where;
                if (shift >= 0) d += "shift to state " + std::to_string(shift);
                for (int r : reds) d += (d.back() == ' ' ? "" : " or ") + std::string("reduce ") + g.ruleText(r);
                t.base.conflicts.push_back(d);
            }
        }
    t.base.states = static_cast<int>(n);
}

// ---- LL(1): rewrite the grammar, then FIRST and FOLLOW ---------------------------

std::vector<GrammarRule> llRewrite(const std::vector<GrammarRule>& in, std::vector<std::string>& notes) {
    std::vector<std::string> order;
    std::map<std::string, std::vector<std::vector<std::string>>> alts;
    for (const auto& r : in) {
        if (!alts.count(r.lhs)) order.push_back(r.lhs);
        alts[r.lhs].push_back(r.rhs);
    }
    auto fresh = [&](const std::string& base) {
        std::string n = base;
        while (alts.count(n)) n += "'";
        return n;
    };
    // Immediate left recursion: A -> A a | b  becomes  A -> b A' ; A' -> a A' | e.
    std::vector<std::string> removed;
    size_t originals = order.size();
    for (size_t k = 0; k < originals; ++k) {
        const std::string a = order[k];
        std::vector<std::vector<std::string>> rec, non;
        for (const auto& rhs : alts[a]) (!rhs.empty() && rhs[0] == a ? rec : non).push_back(rhs);
        if (rec.empty() || non.empty()) continue;
        std::string tail = fresh(a + "_tail");
        std::vector<std::vector<std::string>> newA, newT;
        for (auto b : non) { b.push_back(tail); newA.push_back(b); }
        for (const auto& r : rec) {
            std::vector<std::string> x(r.begin() + 1, r.end());
            x.push_back(tail);
            newT.push_back(x);
        }
        newT.push_back({});
        alts[a] = newA;
        alts[tail] = newT;
        order.push_back(tail);
        removed.push_back(a);
    }
    // A one-rule nonterminal at the start of an alternative (decl_pushed is
    // decl_specs with an action) hides a common first symbol from factoring:
    // put its one rule in its place, as often as that reveals more.
    int inlined = 0;
    for (bool again = true; again && inlined < 1000;) {
        again = false;
        for (const auto& a : order)
            for (auto& rhs : alts[a]) {
                if (rhs.empty() || rhs[0] == a || !alts.count(rhs[0]) || alts[rhs[0]].size() != 1) continue;
                const auto& only = alts[rhs[0]][0];
                if (!only.empty() && only[0] == rhs[0]) continue;
                std::vector<std::string> x(only);
                x.insert(x.end(), rhs.begin() + 1, rhs.end());
                rhs = x;
                ++inlined;
                again = true;
            }
    }
    // Left factoring: A -> p x | p y  becomes  A -> p A_f ; A_f -> x | y.
    int factored = 0;
    bool changed = true;
    while (changed && factored < 10000) {
        changed = false;
        for (size_t k = 0; k < order.size() && !changed; ++k) {
            const std::string a = order[k];
            auto as = alts[a];
            std::map<std::string, std::vector<size_t>> byFirst;
            for (size_t i = 0; i < as.size(); ++i) if (!as[i].empty()) byFirst[as[i][0]].push_back(i);
            for (const auto& [sym, idx] : byFirst) {
                if (idx.size() < 2) continue;
                size_t len = 1;
                for (;; ++len) {
                    bool ok = true;
                    for (size_t i : idx)
                        if (as[i].size() <= len || as[i][len] != as[idx[0]][len]) { ok = false; break; }
                    if (!ok) break;
                }
                std::vector<std::string> prefix(as[idx[0]].begin(), as[idx[0]].begin() + static_cast<long>(len));
                std::string f = fresh(a + "_f" + std::to_string(++factored));
                std::vector<std::vector<std::string>> fAlts, newA;
                std::set<size_t> picked(idx.begin(), idx.end());
                bool placed = false;
                for (size_t i = 0; i < as.size(); ++i) {
                    if (!picked.count(i)) { newA.push_back(as[i]); continue; }
                    fAlts.emplace_back(as[i].begin() + static_cast<long>(len), as[i].end());
                    if (!placed) { auto x = prefix; x.push_back(f); newA.push_back(x); placed = true; }
                }
                alts[a] = newA;
                alts[f] = fAlts;
                order.push_back(f);
                changed = true;
                break;
            }
        }
    }
    std::string list;
    for (size_t i = 0; i < removed.size() && i < 8; ++i) list += (i ? ", " : "") + removed[i];
    notes.push_back("left recursion removed from " + std::to_string(removed.size()) + " nonterminals" +
                    (removed.empty() ? "" : " (" + list + (removed.size() > 8 ? ", ..." : "") + ")"));
    notes.push_back("one-rule nonterminals inlined at the start of an alternative " + std::to_string(inlined) + " times");
    notes.push_back("common prefixes factored out " + std::to_string(factored) + " times");
    std::vector<GrammarRule> out;
    for (const auto& a : order)
        for (const auto& rhs : alts[a]) out.push_back({a, rhs, ""});
    return out;
}

void llTables(Tables& t) {
    const Grammar& g = t.g;
    for (size_t p = 0; p < g.rules.size(); ++p) {
        const Rule& r = g.rules[p];
        TSet f;
        bool nullableRhs = true;
        for (int s : r.rhs) {
            f.addAll(g.first[static_cast<size_t>(s)]);
            if (!g.nullable[static_cast<size_t>(s)]) { nullableRhs = false; break; }
        }
        if (nullableRhs) f.addAll(g.follow[static_cast<size_t>(r.lhs)]);
        for (int x = 0; x < g.nTerm; ++x)
            if (f.has(x)) t.cell[{r.lhs, x}].push_back(static_cast<int>(p));
    }
    // Left recursion the rewriting could not remove (through a nullable
    // prefix, or indirect) makes a predictive parser loop: report it.
    std::map<int, std::set<int>> corner;
    for (const Rule& r : g.rules)
        for (int s : r.rhs) {
            if (!g.term(s)) corner[r.lhs].insert(s);
            if (!g.nullable[static_cast<size_t>(s)]) break;
        }
    for (const auto& [a, next] : corner) {
        std::set<int> seen;
        std::vector<int> work(next.begin(), next.end());
        while (!work.empty()) {
            int b = work.back();
            work.pop_back();
            if (b == a) {
                ++t.base.conflictCount;
                if (t.base.conflicts.size() < 40) t.base.conflicts.push_back("left recursion remains through " + g.names[static_cast<size_t>(a)]);
                break;
            }
            if (seen.insert(b).second && corner.count(b)) for (int c : corner[b]) work.push_back(c);
        }
    }
    int elseTok = g.id.count("'else'") ? g.id.at("'else'") : -1;
    int errorTok = g.id.count("error") ? g.id.at("error") : -1;
    int onError = 0;
    for (auto& [key, prods] : t.cell) {
        std::sort(prods.begin(), prods.end());
        prods.erase(std::unique(prods.begin(), prods.end()), prods.end());
        if (prods.size() < 2) continue;
        // Bison's error token exists only for its error recovery; it never
        // comes from the input, so a conflict on it cannot affect a parse.
        if (key.second == errorTok) { ++onError; continue; }
        std::string where = g.names[static_cast<size_t>(key.first)] + " on " + g.names[static_cast<size_t>(key.second)] + ": ";
        // The dangling else, settled as Bison settles it: the else belongs
        // to the nearest if, i.e. take the production that consumes it.
        if (key.second == elseTok && prods.size() == 2) {
            const Rule& a = g.rules[static_cast<size_t>(prods[0])];
            const Rule& b = g.rules[static_cast<size_t>(prods[1])];
            int take = -1;
            if (!a.rhs.empty() && a.rhs[0] == elseTok && b.rhs.empty()) take = prods[0];
            if (!b.rhs.empty() && b.rhs[0] == elseTok && a.rhs.empty()) take = prods[1];
            if (take >= 0) {
                prods = {take};
                t.base.resolved.push_back(where + "the dangling else, settled as Bison settles it: the else goes to the nearest if");
                continue;
            }
        }
        ++t.base.conflictCount;
        if (t.base.conflicts.size() < 40) {
            std::string d = where;
            for (size_t i = 0; i < prods.size(); ++i) d += (i ? " or " : "") + g.ruleText(prods[i]);
            t.base.conflicts.push_back(d);
        }
    }
    if (onError)
        t.base.notes.push_back(std::to_string(onError) + " conflicts on Bison's error token ignored: it never comes from the input");
    t.base.states = static_cast<int>(t.cell.size());
}

const Tables& tablesFor(const std::string& method) {
    static std::map<std::string, std::unique_ptr<Tables>> cache;
    auto it = cache.find(method);
    if (it != cache.end()) return *it->second;
    auto t = std::make_unique<Tables>();
    t->method = method;
    t->base.method = method;
    const auto& rules = bisonGrammar().rules;
    if (method == "ll1") {
        t->ll = true;
        t->g = build(llRewrite(rules, t->base.notes));
        llTables(*t);
    } else {
        t->g = build(rules);
        if (method == "lr0" || method == "slr") {
            lrTables(*t, lr0Automaton(t->g));
        } else {
            Automaton c = lr1Automaton(t->g);
            if (method == "lalr") {
                t->base.notes.push_back("built from " + std::to_string(c.kernels.size()) +
                                        " canonical LR(1) states, merged by their cores");
                lrTables(*t, lalrAutomaton(c));
            } else {
                lrTables(*t, c);
            }
        }
    }
    t->base.rules = static_cast<int>(t->g.rules.size());
    t->base.terminals = t->g.nTerm;
    t->base.nonterminals = static_cast<int>(t->g.names.size()) - t->g.nTerm;
    return *(cache[method] = std::move(t));
}

// The terminals Bison's token feed produced, typedef names and the nesting
// limit included (BisonFrontEnd::retagged).
std::vector<int> classify(const Grammar& g, const std::vector<Token>& toks,
                          const std::vector<std::pair<size_t, int>>& retagged) {
    const BisonGrammar& bg = bisonGrammar();
    std::map<Tok, int> of;
    for (const auto& kv : bg.tokens) of[kv.first] = g.id.at(kv.second);
    std::vector<int> in;
    for (const Token& t : toks) {
        auto it = of.find(t.type);
        in.push_back(it == of.end() ? g.id.at(bg.lexError) : it->second);
    }
    for (const auto& [i, kind] : retagged)
        if (i < in.size()) in[i] = g.id.at(kind == 1 ? bg.typedefName : bg.lexError);
    if (in.empty() || in.back() != g.endTok) in.push_back(g.endTok);
    return in;
}

std::string expectedText(const Grammar& g, const std::vector<int>& terms) {
    std::string s;
    int shown = 0;
    for (int x : terms) {
        if (g.names[static_cast<size_t>(x)] == "error") continue;
        if (shown == 6) { s += ", ..."; break; }
        s += (shown++ ? ", " : "") + g.names[static_cast<size_t>(x)];
    }
    return s;
}

void syntaxError(DiagnosticSink& sink, const std::string& method, const Token& tok, const std::string& expected) {
    std::string found = tok.type == Tok::END_OF_FILE ? "end of file" : "'" + tok.lexeme + "'";
    sink.add(tok.line, tok.col, methodName(method) + " parser: unexpected " + found +
             (expected.empty() ? "" : "; expected " + expected));
}

const Token& tokenAt(const std::vector<Token>& toks, size_t i) {
    return toks[std::min(i, toks.size() - 1)];
}

bool runLR(const Tables& t, const std::vector<int>& in, const std::vector<Token>& toks, ParserReport& rep,
           DiagnosticSink& sink) {
    const Grammar& g = t.g;
    std::vector<int> stack{0};
    size_t i = 0;
    for (long long steps = 0; steps < 50000000; ++steps) {
        int s = stack.back();
        if (t.accepting[static_cast<size_t>(s)]) {
            if (rep.steps.size() < 400) rep.steps.push_back("s" + std::to_string(s) + "   accept");
            return true;
        }
        int a = in[i];
        auto it = t.act[static_cast<size_t>(s)].find(a);
        if (it == t.act[static_cast<size_t>(s)].end() || it->second.empty()) {
            std::vector<int> exp;
            for (const auto& [x, acts] : t.act[static_cast<size_t>(s)]) if (!acts.empty()) exp.push_back(x);
            syntaxError(sink, t.method, tokenAt(toks, i), expectedText(g, exp));
            if (rep.steps.size() < 400) rep.steps.push_back("s" + std::to_string(s) + "   " + g.names[static_cast<size_t>(a)] + "   error");
            return false;
        }
        const Act& x = it->second[0];
        if (x.kind == 's') {
            if (rep.steps.size() < 400)
                rep.steps.push_back("s" + std::to_string(s) + "   " + g.names[static_cast<size_t>(a)] + "   shift, go to s" + std::to_string(x.target));
            stack.push_back(x.target);
            if (i + 1 < in.size()) ++i;
        } else {
            const Rule& r = g.rules[static_cast<size_t>(x.target)];
            stack.resize(stack.size() - r.rhs.size());
            stack.push_back(t.go[static_cast<size_t>(stack.back())].at(r.lhs));
            if (rep.steps.size() < 400)
                rep.steps.push_back("s" + std::to_string(s) + "   " + g.names[static_cast<size_t>(a)] + "   reduce " + g.ruleText(x.target));
        }
    }
    sink.add(1, 1, "internal error: the parse did not finish");
    return false;
}

bool runLL(const Tables& t, const std::vector<int>& in, const std::vector<Token>& toks, ParserReport& rep,
           DiagnosticSink& sink) {
    const Grammar& g = t.g;
    std::vector<int> stack{g.start};
    size_t i = 0;
    for (long long steps = 0; steps < 50000000 && !stack.empty(); ++steps) {
        int x = stack.back(), a = in[i];
        std::string top = g.names[static_cast<size_t>(x)] + "   " + g.names[static_cast<size_t>(a)] + "   ";
        if (g.term(x)) {
            if (x != a) {
                syntaxError(sink, t.method, tokenAt(toks, i), g.names[static_cast<size_t>(x)]);
                return false;
            }
            if (rep.steps.size() < 400) rep.steps.push_back(top + "match");
            stack.pop_back();
            if (i + 1 < in.size()) ++i;
            continue;
        }
        auto it = t.cell.find({x, a});
        if (it == t.cell.end()) {
            std::vector<int> exp;
            for (int y = 0; y < g.nTerm; ++y) if (t.cell.count({x, y})) exp.push_back(y);
            syntaxError(sink, t.method, tokenAt(toks, i), expectedText(g, exp));
            return false;
        }
        int p = it->second[0];
        if (rep.steps.size() < 400) rep.steps.push_back(top + "expand " + g.ruleText(p));
        stack.pop_back();
        const auto& rhs = g.rules[static_cast<size_t>(p)].rhs;
        for (auto r = rhs.rbegin(); r != rhs.rend(); ++r) stack.push_back(*r);
    }
    if (rep.steps.size() < 400) rep.steps.push_back("accept");
    return stack.empty();
}

}  // namespace

ParserReport describeTables(const std::string& method) { return tablesFor(method).base; }

TableFrontEnd::TableFrontEnd(std::string method, std::vector<Token> tokens, std::string filename)
    : method_(std::move(method)), toks_(std::move(tokens)), file_(std::move(filename)) {}

std::unique_ptr<Program> TableFrontEnd::parseProgram() {
    const Tables& t = tablesFor(method_);
    report_ = t.base;
    BisonFrontEnd bison(toks_, file_);
    std::unique_ptr<Program> prog = bison.parseProgram();
    if (t.base.conflictCount) {
        sink_.add(1, 1, methodName(method_) + " cannot parse this grammar: its table has " +
                        std::to_string(t.base.conflictCount) + " conflict" + (t.base.conflictCount == 1 ? "" : "s") +
                        " (first: " + t.base.conflicts.front() + "); choose another parser");
        return prog;
    }
    std::vector<int> in = classify(t.g, toks_, bison.retagged());
    report_.parsed = true;
    report_.accepted = t.ll ? runLL(t, in, toks_, report_, sink_) : runLR(t, in, toks_, report_, sink_);
    if (report_.accepted && !bison.errors().empty())
        sink_.add(bison.errors()[0].line, bison.errors()[0].col,
                  "internal error: Bison rejected what the " + methodName(method_) + " table accepted: " + bison.errors()[0].message);
    return prog;
}

}  // namespace minic
