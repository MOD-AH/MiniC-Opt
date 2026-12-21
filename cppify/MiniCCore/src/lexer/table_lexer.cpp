// Cppify — the Explorer's lexers: flex, Thompson/subset/Hopcroft, and the
// direct followpos construction, behind the re2c lexer's actions (see
// include/table_lexer.h)
#include "table_lexer.h"
#include <algorithm>
#include <bitset>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>

// flex's reentrant interface (src/lexer/lexer_flex.cpp, prefix "mcflex").
typedef void* yyscan_t;
struct yy_buffer_state;
int mcflexlex_init(yyscan_t* scanner);
int mcflexlex_destroy(yyscan_t scanner);
int mcflexlex(yyscan_t scanner);
yy_buffer_state* mcflex_scan_bytes(const char* bytes, size_t len, yyscan_t scanner);
void mcflex_delete_buffer(yy_buffer_state* b, yyscan_t scanner);
size_t mcflexget_leng(yyscan_t scanner);

namespace minic {
namespace {

// ---- regular expressions ------------------------------------------------------

using CharSet = std::bitset<256>;

struct Rx {
    enum Kind { SET, CAT, ALT, STAR, PLUS, OPT, EMPTY, END } kind;
    CharSet set;              // SET
    std::vector<int> kids;    // CAT, ALT: two; STAR, PLUS, OPT: one
    int rule = -1;            // END: the rule it ends
    Rx(Kind k, CharSet s = {}, std::vector<int> c = {}, int r = -1) : kind(k), set(s), kids(std::move(c)), rule(r) {}
};

class RxParser {
public:
    RxParser(std::vector<Rx>& nodes, const std::string& s) : n_(nodes), s_(s) {}
    int parse() {
        int r = alt();
        if (i_ != s_.size()) throw std::runtime_error("bad token rule: " + s_);
        return r;
    }

private:
    std::vector<Rx>& n_;
    const std::string& s_;
    size_t i_ = 0;

    int node(Rx r) { n_.push_back(std::move(r)); return static_cast<int>(n_.size()) - 1; }
    int cat(int a, int b) { return a < 0 ? b : node({Rx::CAT, {}, {a, b}}); }
    int alt() {
        int a = seq();
        while (i_ < s_.size() && s_[i_] == '|') { ++i_; a = node({Rx::ALT, {}, {a, seq()}}); }
        return a;
    }
    int seq() {
        int a = -1;
        while (i_ < s_.size() && s_[i_] != '|' && s_[i_] != ')') a = cat(a, post());
        return a < 0 ? node({Rx::EMPTY, {}, {}}) : a;
    }
    int post() {
        int a = atom();
        while (i_ < s_.size() && (s_[i_] == '*' || s_[i_] == '+' || s_[i_] == '?')) {
            char op = s_[i_++];
            a = node({op == '*' ? Rx::STAR : op == '+' ? Rx::PLUS : Rx::OPT, {}, {a}});
        }
        return a;
    }
    unsigned char esc() {
        if (s_[i_] != '\\') return static_cast<unsigned char>(s_[i_++]);
        ++i_;
        char x = s_[i_++];
        switch (x) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case 'x': {
                int v = std::stoi(s_.substr(i_, 2), nullptr, 16);
                i_ += 2;
                return static_cast<unsigned char>(v);
            }
            default: return static_cast<unsigned char>(x);
        }
    }
    int atom() {
        char ch = s_[i_];
        if (ch == '(') {
            ++i_;
            int a = alt();
            ++i_;   // ')'
            return a;
        }
        if (ch == '"') {
            ++i_;
            int a = -1;
            while (s_[i_] != '"') {
                CharSet c;
                c.set(esc());
                a = cat(a, node({Rx::SET, c, {}}));
            }
            ++i_;
            return a < 0 ? node({Rx::EMPTY, {}, {}}) : a;
        }
        if (ch == '[') {
            ++i_;
            bool neg = s_[i_] == '^';
            if (neg) ++i_;
            CharSet c;
            while (s_[i_] != ']') {
                unsigned char lo = esc();
                if (s_[i_] == '-' && s_[i_ + 1] != ']') {
                    ++i_;
                    unsigned char hi = esc();
                    for (int x = lo; x <= hi; ++x) c.set(static_cast<size_t>(x));
                } else {
                    c.set(lo);
                }
            }
            ++i_;
            if (neg) c.flip();
            return node({Rx::SET, c, {}});
        }
        CharSet c;
        c.set(esc());
        return node({Rx::SET, c, {}});
    }
};

// Every rule as one tree: ALT over (rule_i . END_i), for the direct method;
// the rule roots alone, for Thompson's construction.
struct RuleTrees {
    std::vector<Rx> nodes;
    std::vector<int> roots;       // per rule
    std::vector<int> classOf;     // byte -> class
    int classes = 0;
    std::vector<std::vector<bool>> setClasses;   // per SET node: the classes it contains
};

RuleTrees parseRules() {
    RuleTrees t;
    for (const auto& r : tokenRules()) t.roots.push_back(RxParser(t.nodes, r.regex).parse());
    // Byte classes: bytes no rule tells apart behave as one symbol.
    std::map<std::string, int> sig;
    t.classOf.assign(256, 0);
    for (int b = 0; b < 256; ++b) {
        std::string key;
        for (const Rx& x : t.nodes) if (x.kind == Rx::SET) key += x.set.test(static_cast<size_t>(b)) ? '1' : '0';
        auto it = sig.find(key);
        if (it == sig.end()) it = sig.emplace(key, static_cast<int>(sig.size())).first;
        t.classOf[static_cast<size_t>(b)] = it->second;
    }
    t.classes = static_cast<int>(sig.size());
    t.setClasses.assign(t.nodes.size(), {});
    for (size_t i = 0; i < t.nodes.size(); ++i) {
        if (t.nodes[i].kind != Rx::SET) continue;
        t.setClasses[i].assign(static_cast<size_t>(t.classes), false);
        for (int b = 0; b < 256; ++b)
            if (t.nodes[i].set.test(static_cast<size_t>(b))) t.setClasses[i][static_cast<size_t>(t.classOf[static_cast<size_t>(b)])] = true;
    }
    return t;
}

// A DFA over byte classes: next[state][class] (-1: no move), accept[state]
// the rule it accepts (-1: none; lower rule numbers win, as in re2c and flex).
struct Dfa {
    int start = 0;
    std::vector<std::vector<int>> next;
    std::vector<int> accept;
};

int longestMatch(const Dfa& d, const std::vector<int>& classOf, const char* p, const char* end, const char*& mEnd) {
    int s = d.start, best = -1;
    for (const char* q = p; q < end;) {
        int t = d.next[static_cast<size_t>(s)][static_cast<size_t>(classOf[static_cast<unsigned char>(*q)])];
        if (t < 0) break;
        s = t;
        ++q;
        if (d.accept[static_cast<size_t>(s)] >= 0) { best = d.accept[static_cast<size_t>(s)]; mEnd = q; }
    }
    return best;
}

// ---- Thompson's construction, subset construction, Hopcroft ----------------------

struct Nfa {
    struct State {
        std::vector<std::pair<int, int>> edges;   // (SET node, or -1 for epsilon; target)
        int accept = -1;
    };
    std::vector<State> s;
    int add() { s.emplace_back(); return static_cast<int>(s.size()) - 1; }
};

std::pair<int, int> thompson(const RuleTrees& t, int n, Nfa& a) {
    const Rx& x = t.nodes[static_cast<size_t>(n)];
    int in = a.add(), out = a.add();
    auto eps = [&](int from, int to) { a.s[static_cast<size_t>(from)].edges.push_back({-1, to}); };
    switch (x.kind) {
        case Rx::SET: a.s[static_cast<size_t>(in)].edges.push_back({n, out}); break;
        case Rx::EMPTY: eps(in, out); break;
        case Rx::CAT: {
            auto l = thompson(t, x.kids[0], a), r = thompson(t, x.kids[1], a);
            eps(in, l.first); eps(l.second, r.first); eps(r.second, out);
            break;
        }
        case Rx::ALT: {
            auto l = thompson(t, x.kids[0], a), r = thompson(t, x.kids[1], a);
            eps(in, l.first); eps(in, r.first); eps(l.second, out); eps(r.second, out);
            break;
        }
        default: {   // STAR, PLUS, OPT
            auto b = thompson(t, x.kids[0], a);
            eps(in, b.first);
            eps(b.second, out);
            if (x.kind != Rx::PLUS) eps(in, out);
            if (x.kind != Rx::OPT) eps(b.second, b.first);
            break;
        }
    }
    return {in, out};
}

std::vector<int> epsClosure(const Nfa& a, std::vector<int> set) {
    std::set<int> seen(set.begin(), set.end());
    while (!set.empty()) {
        int q = set.back();
        set.pop_back();
        for (const auto& e : a.s[static_cast<size_t>(q)].edges)
            if (e.first < 0 && seen.insert(e.second).second) set.push_back(e.second);
    }
    return {seen.begin(), seen.end()};
}

Dfa subsetConstruction(const RuleTrees& t, const Nfa& a, int start) {
    Dfa d;
    std::map<std::vector<int>, int> index;
    std::vector<std::vector<int>> sets;
    auto add = [&](const std::vector<int>& s) {
        auto it = index.find(s);
        if (it != index.end()) return it->second;
        int id = static_cast<int>(sets.size());
        index[s] = id;
        sets.push_back(s);
        int acc = -1;
        for (int q : s) {
            int r = a.s[static_cast<size_t>(q)].accept;
            if (r >= 0 && (acc < 0 || r < acc)) acc = r;
        }
        d.accept.push_back(acc);
        d.next.emplace_back(static_cast<size_t>(t.classes), -1);
        return id;
    };
    d.start = add(epsClosure(a, {start}));
    for (size_t i = 0; i < sets.size(); ++i)
        for (int c = 0; c < t.classes; ++c) {
            std::vector<int> move;
            for (int q : sets[i])
                for (const auto& e : a.s[static_cast<size_t>(q)].edges)
                    if (e.first >= 0 && t.setClasses[static_cast<size_t>(e.first)][static_cast<size_t>(c)]) move.push_back(e.second);
            if (move.empty()) continue;
            int target = add(epsClosure(a, move));
            d.next[i][static_cast<size_t>(c)] = target;
        }
    return d;
}

// Hopcroft's algorithm: refine the partition by accepted rule until no class
// of symbols splits a block. A missing move goes to an explicit dead state.
Dfa hopcroft(const Dfa& d, int classes) {
    int n = static_cast<int>(d.accept.size()), dead = n;
    auto delta = [&](int q, int c) {
        if (q == dead) return dead;
        int t = d.next[static_cast<size_t>(q)][static_cast<size_t>(c)];
        return t < 0 ? dead : t;
    };
    std::vector<std::vector<std::vector<int>>> inv(static_cast<size_t>(classes), std::vector<std::vector<int>>(static_cast<size_t>(n) + 1));
    for (int q = 0; q <= n; ++q)
        for (int c = 0; c < classes; ++c) inv[static_cast<size_t>(c)][static_cast<size_t>(delta(q, c))].push_back(q);
    std::vector<int> blockOf(static_cast<size_t>(n) + 1);
    std::vector<std::vector<int>> blocks;
    std::map<int, int> byAccept;
    for (int q = 0; q <= n; ++q) {
        int key = q == dead ? -1 : d.accept[static_cast<size_t>(q)];
        auto it = byAccept.find(key);
        if (it == byAccept.end()) { it = byAccept.emplace(key, static_cast<int>(blocks.size())).first; blocks.emplace_back(); }
        blocks[static_cast<size_t>(it->second)].push_back(q);
        blockOf[static_cast<size_t>(q)] = it->second;
    }
    std::vector<int> work;
    std::vector<bool> queued(blocks.size(), true);
    for (size_t b = 0; b < blocks.size(); ++b) work.push_back(static_cast<int>(b));
    while (!work.empty()) {
        int a = work.back();
        work.pop_back();
        queued[static_cast<size_t>(a)] = false;
        std::vector<int> splitter = blocks[static_cast<size_t>(a)];
        for (int c = 0; c < classes; ++c) {
            std::map<int, std::vector<int>> hit;
            for (int q : splitter)
                for (int p : inv[static_cast<size_t>(c)][static_cast<size_t>(q)]) hit[blockOf[static_cast<size_t>(p)]].push_back(p);
            for (auto& [y, part] : hit) {
                std::sort(part.begin(), part.end());
                part.erase(std::unique(part.begin(), part.end()), part.end());
                if (part.size() == blocks[static_cast<size_t>(y)].size()) continue;
                std::set<int> moving(part.begin(), part.end());
                std::vector<int> rest;
                for (int q : blocks[static_cast<size_t>(y)]) if (!moving.count(q)) rest.push_back(q);
                int z = static_cast<int>(blocks.size());
                blocks[static_cast<size_t>(y)] = rest;
                blocks.push_back(part);
                queued.push_back(false);
                for (int q : part) blockOf[static_cast<size_t>(q)] = z;
                if (queued[static_cast<size_t>(y)]) { work.push_back(z); queued[static_cast<size_t>(z)] = true; }
                else {
                    int smaller = part.size() < rest.size() ? z : y;
                    work.push_back(smaller);
                    queued[static_cast<size_t>(smaller)] = true;
                }
            }
        }
    }
    Dfa m;
    int deadBlock = blockOf[static_cast<size_t>(dead)];
    std::map<int, int> id;   // block -> minimized state
    for (size_t b = 0; b < blocks.size(); ++b)
        if (static_cast<int>(b) != deadBlock && !blocks[b].empty()) id[static_cast<int>(b)] = static_cast<int>(id.size());
    m.next.assign(id.size(), std::vector<int>(static_cast<size_t>(classes), -1));
    m.accept.assign(id.size(), -1);
    for (const auto& [b, s] : id) {
        int rep = blocks[static_cast<size_t>(b)][0];
        m.accept[static_cast<size_t>(s)] = d.accept[static_cast<size_t>(rep)];
        for (int c = 0; c < classes; ++c) {
            int tb = blockOf[static_cast<size_t>(delta(rep, c))];
            if (tb != deadBlock) m.next[static_cast<size_t>(s)][static_cast<size_t>(c)] = id.at(tb);
        }
    }
    m.start = id.at(blockOf[static_cast<size_t>(d.start)]);
    return m;
}

// ---- the direct method: firstpos, lastpos, followpos ------------------------------

struct Direct {
    Dfa dfa;
    int positions = 0;
};

Direct directMethod(RuleTrees t) {
    // Augment: ALT over (rule_i . END_i).
    int root = -1;
    for (size_t r = 0; r < t.roots.size(); ++r) {
        t.nodes.push_back({Rx::END, {}, {}, static_cast<int>(r)});
        int end = static_cast<int>(t.nodes.size()) - 1;
        t.nodes.push_back({Rx::CAT, {}, {t.roots[r], end}});
        int c = static_cast<int>(t.nodes.size()) - 1;
        if (root < 0) root = c;
        else { t.nodes.push_back({Rx::ALT, {}, {root, c}}); root = static_cast<int>(t.nodes.size()) - 1; }
    }
    size_t n = t.nodes.size();
    std::vector<int> posOf(n, -1), nodeOfPos;
    for (size_t i = 0; i < n; ++i)
        if (t.nodes[i].kind == Rx::SET || t.nodes[i].kind == Rx::END) { posOf[i] = static_cast<int>(nodeOfPos.size()); nodeOfPos.push_back(static_cast<int>(i)); }
    std::vector<bool> nullable(n);
    std::vector<std::set<int>> first(n), last(n), follow(nodeOfPos.size());
    // Children are created before parents, so one pass in index order suffices.
    for (size_t i = 0; i < n; ++i) {
        const Rx& x = t.nodes[i];
        auto k = [&](int j) { return static_cast<size_t>(x.kids[static_cast<size_t>(j)]); };
        switch (x.kind) {
            case Rx::SET: case Rx::END: nullable[i] = false; first[i] = last[i] = {posOf[i]}; break;
            case Rx::EMPTY: nullable[i] = true; break;
            case Rx::ALT:
                nullable[i] = nullable[k(0)] || nullable[k(1)];
                first[i] = first[k(0)]; first[i].insert(first[k(1)].begin(), first[k(1)].end());
                last[i] = last[k(0)]; last[i].insert(last[k(1)].begin(), last[k(1)].end());
                break;
            case Rx::CAT:
                nullable[i] = nullable[k(0)] && nullable[k(1)];
                first[i] = first[k(0)];
                if (nullable[k(0)]) first[i].insert(first[k(1)].begin(), first[k(1)].end());
                last[i] = last[k(1)];
                if (nullable[k(1)]) last[i].insert(last[k(0)].begin(), last[k(0)].end());
                for (int p : last[k(0)]) follow[static_cast<size_t>(p)].insert(first[k(1)].begin(), first[k(1)].end());
                break;
            default:   // STAR, PLUS, OPT
                nullable[i] = x.kind != Rx::PLUS || nullable[k(0)];
                first[i] = first[k(0)];
                last[i] = last[k(0)];
                if (x.kind != Rx::OPT)
                    for (int p : last[k(0)]) follow[static_cast<size_t>(p)].insert(first[k(0)].begin(), first[k(0)].end());
                break;
        }
    }
    Direct out;
    out.positions = static_cast<int>(nodeOfPos.size());
    Dfa& d = out.dfa;
    std::map<std::set<int>, int> index;
    std::vector<std::set<int>> states;
    auto add = [&](const std::set<int>& s) {
        auto it = index.find(s);
        if (it != index.end()) return it->second;
        int id = static_cast<int>(states.size());
        index[s] = id;
        states.push_back(s);
        int acc = -1;
        for (int p : s) {
            const Rx& x = t.nodes[static_cast<size_t>(nodeOfPos[static_cast<size_t>(p)])];
            if (x.kind == Rx::END && (acc < 0 || x.rule < acc)) acc = x.rule;
        }
        d.accept.push_back(acc);
        d.next.emplace_back(static_cast<size_t>(t.classes), -1);
        return id;
    };
    d.start = add(first[static_cast<size_t>(root)]);
    for (size_t i = 0; i < states.size(); ++i)
        for (int c = 0; c < t.classes; ++c) {
            std::set<int> u;
            for (int p : states[i]) {
                int node = nodeOfPos[static_cast<size_t>(p)];
                if (t.nodes[static_cast<size_t>(node)].kind == Rx::SET && t.setClasses[static_cast<size_t>(node)][static_cast<size_t>(c)])
                    u.insert(follow[static_cast<size_t>(p)].begin(), follow[static_cast<size_t>(p)].end());
            }
            if (u.empty()) continue;
            int target = add(u);
            d.next[i][static_cast<size_t>(c)] = target;
        }
    return out;
}

// ---- the three matchers ----------------------------------------------------------

struct Automata {
    RuleTrees trees;
    Dfa minimized, direct;
    LexerAutomatonInfo info;
};

const Automata& automata() {
    static const Automata a = [] {
        Automata x;
        x.trees = parseRules();
        Nfa nfa;
        int start = nfa.add();
        for (size_t r = 0; r < x.trees.roots.size(); ++r) {
            auto f = thompson(x.trees, x.trees.roots[r], nfa);
            nfa.s[static_cast<size_t>(start)].edges.push_back({-1, f.first});
            nfa.s[static_cast<size_t>(f.second)].accept = static_cast<int>(r);
        }
        Dfa subset = subsetConstruction(x.trees, nfa, start);
        x.minimized = hopcroft(subset, x.trees.classes);
        Direct dm = directMethod(x.trees);
        x.direct = dm.dfa;
        x.info.rules = static_cast<int>(x.trees.roots.size());
        x.info.byteClasses = x.trees.classes;
        x.info.nfaStates = static_cast<int>(nfa.s.size());
        x.info.subsetStates = static_cast<int>(subset.accept.size());
        x.info.minimizedStates = static_cast<int>(x.minimized.accept.size());
        x.info.directStates = static_cast<int>(dm.dfa.accept.size());
        x.info.directMinimizedStates = static_cast<int>(hopcroft(dm.dfa, x.trees.classes).accept.size());
        x.info.positions = dm.positions;
        return x;
    }();
    return a;
}

class DfaMatcher : public TokenMatcher {
public:
    explicit DfaMatcher(const Dfa& d) : d_(d) {}
    int match(const char* p, const char* end, const char*& mEnd) override {
        return longestMatch(d_, automata().trees.classOf, p, end, mEnd);
    }

private:
    const Dfa& d_;
};

// flex's scanner, positioned at p. It reads on from where its last token
// ended, so it is restarted (on a copy of the rest of the input) only when
// the lexer moved elsewhere, as after a numeric suffix or a directive.
class FlexMatcher : public TokenMatcher {
public:
    FlexMatcher() { mcflexlex_init(&scanner_); }
    ~FlexMatcher() override {
        if (buf_) mcflex_delete_buffer(buf_, scanner_);
        mcflexlex_destroy(scanner_);
    }
    int match(const char* p, const char* end, const char*& mEnd) override {
        if (p != at_) {
            if (buf_) mcflex_delete_buffer(buf_, scanner_);
            buf_ = mcflex_scan_bytes(p, static_cast<size_t>(end - p), scanner_);
            at_ = p;
        }
        int rule = mcflexlex(scanner_) - 1;
        if (rule < 0) return -1;
        at_ += mcflexget_leng(scanner_);
        mEnd = at_;
        return rule;
    }

private:
    yyscan_t scanner_ = nullptr;
    yy_buffer_state* buf_ = nullptr;
    const char* at_ = nullptr;
};

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }
bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::string decode(const char* p, const char* e) {
    std::string v;
    while (p < e) {
        char ch = *p++;
        if (ch != '\\') { v += ch; continue; }
        if (p >= e) break;
        char x = *p++;
        switch (x) {
            case 'n':  v += '\n'; break;
            case 't':  v += '\t'; break;
            case 'r':  v += '\r'; break;
            case '0':  v += '\0'; break;
            default:   v += x;    break;
        }
    }
    return v;
}

}  // namespace

std::unique_ptr<TokenMatcher> makeMatcher(const std::string& kind) {
    if (kind == "flex") return std::make_unique<FlexMatcher>();
    return std::make_unique<DfaMatcher>(kind == "direct" ? automata().direct : automata().minimized);
}

LexerAutomatonInfo lexerAutomatonInfo() { return automata().info; }

TableLexer::TableLexer(std::string kind, std::string source, std::string filename)
    : kind_(std::move(kind)), src_(std::move(source)), file_(std::move(filename)), matcher_(makeMatcher(kind_)) {}

void TableLexer::moveTo(const char* p) {
    for (const char* q = cur_; q < p; ++q)
        if (*q == '\n') { ++line_; lineStart_ = q + 1; }
    cur_ = p;
}

bool TableLexer::atLineStart(const char* p) const {
    const char* base = src_.c_str();
    while (p > base && blank(p[-1])) --p;
    return p == base || p[-1] == '\n';
}

// The re2c lexer's directive and macro handling, unchanged.
void TableLexer::directive(const char* p, int l, int c) {
    const char* end = src_.c_str() + src_.size();
    std::string text;
    for (;;) {
        char ch = p < end ? *p : '\0';
        if (ch == '\0' || ch == '\n') break;
        if (ch == '\\' && (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n'))) {
            p += p[1] == '\r' ? 3 : 2;
            text += ' ';
            continue;
        }
        if (ch == '/' && p[1] == '/') {
            while (p < end && *p != '\n' && *p != '\0') ++p;
            break;
        }
        if (ch == '/' && p[1] == '*') {
            p += 2;
            while (p < end && *p != '\0' && !(*p == '*' && p[1] == '/')) ++p;
            if (p < end && *p != '\0') p += 2;
            text += ' ';
            continue;
        }
        text += ch;
        ++p;
    }
    moveTo(p);
    pp_.directive(text, l, c, errors_);
}

void TableLexer::expandMacro(const std::string& name, int l, int c, std::vector<Token>& out) {
    TableLexer sub(kind_, pp_.body(name), file_);
    sub.pp_ = pp_.forExpansionOf(name);
    std::vector<Token> toks = sub.tokenize();
    for (const auto& e : sub.errors_) errors_.push_back({l, c, e.message});
    for (auto& t : toks) {
        if (t.type == Tok::END_OF_FILE) break;
        t.line = l;
        t.col = c;
        out.push_back(std::move(t));
    }
}

// The re2c lexer's loop and actions, with the rule found by the matcher.
std::vector<Token> TableLexer::tokenize() {
    std::vector<Token> out;
    const char* end = src_.c_str() + src_.size();
    cur_ = lineStart_ = src_.c_str();
    line_ = 1;
    const auto& rules = tokenRules();
    for (;;) {
        const char* tok = cur_;
        const int l = line_, c = static_cast<int>(tok - lineStart_) + 1;
        auto emit = [&](Tok t, std::string lexeme) { out.push_back(Token{t, std::move(lexeme), l, c}); };
        auto error = [&](const std::string& m) { errors_.push_back({l, c, m}); };
        if (tok >= end) {
            pp_.finish(errors_);
            emit(Tok::END_OF_FILE, "<end of file>");
            return out;
        }
        if (pp_.skipping() && !blank(*tok) && *tok != '\n' && *tok != '\0' && !(*tok == '#' && atLineStart(tok))) {
            const char* p = tok;
            while (p < end && *p != '\n' && *p != '\0') ++p;
            if (p < end && *p == '\n') ++p;
            moveTo(p);
            continue;
        }
        const char* m = tok;
        int rule = matcher_->match(tok, end, m);
        if (rule < 0) {   // no rule matches: cannot happen while the last rule is any byte
            error(std::string("unexpected character '") + *tok + "'");
            emit(Tok::ERROR, std::string(1, *tok));
            moveTo(tok + 1);
            continue;
        }
        const TokenRule& r = rules[static_cast<size_t>(rule)];
        switch (r.kind) {
            case RuleKind::SKIP:
                moveTo(m);
                break;
            case RuleKind::OPEN_COMMENT: {
                error("unterminated block comment");
                const char* p = m;
                while (p < end && *p != '\0') ++p;
                moveTo(p);
                break;
            }
            case RuleKind::HASH:
                if (atLineStart(tok)) { directive(tok, l, c); break; }
                error("unexpected character '#'");
                emit(Tok::ERROR, "#");
                moveTo(m);
                break;
            case RuleKind::EMIT:
                emit(r.tok, std::string(tok, m));
                moveTo(m);
                break;
            case RuleKind::IDENT: {
                std::string name(tok, m);
                moveTo(m);
                if (pp_.isMacro(name)) expandMacro(name, l, c, out);
                else emit(Tok::IDENT, name);
                break;
            }
            case RuleKind::HEX: {
                std::string digits(tok + 2, m), suffix;
                const char* p = m;
                while (p < end && (*p == 'u' || *p == 'U' || *p == 'l' || *p == 'L')) suffix += *p++;
                if (p < end && identChar(*p)) {
                    error("malformed numeric literal '0x" + digits + std::string(1, *p) + "'");
                    while (p < end && identChar(*p)) ++p;
                    moveTo(p);
                    emit(Tok::ERROR, "0x" + digits);
                    break;
                }
                moveTo(p);
                emit(Tok::INT_LIT, std::to_string(std::stoull(digits, nullptr, 16)) + suffix);
                break;
            }
            case RuleKind::FLOAT: {
                std::string lex(tok, m);
                const char* p = m;
                if (p < end && (*p == 'f' || *p == 'F')) ++p;
                if (p < end && (std::isalpha(static_cast<unsigned char>(*p)) || *p == '_')) {
                    error("malformed numeric literal '" + lex + std::string(1, *p) + "'");
                    while (p < end && identChar(*p)) lex += *p++;
                    moveTo(p);
                    emit(Tok::ERROR, lex);
                    break;
                }
                moveTo(p);
                emit(Tok::FLOAT_LIT, lex);
                break;
            }
            case RuleKind::INT: {
                std::string lex(tok, m);
                const char* p = m;
                while (p < end && (*p == 'u' || *p == 'U' || *p == 'l' || *p == 'L')) lex += *p++;
                if (p < end && (std::isalpha(static_cast<unsigned char>(*p)) || *p == '_')) {
                    error("malformed numeric literal '" + lex + std::string(1, *p) + "'");
                    while (p < end && identChar(*p)) lex += *p++;
                    moveTo(p);
                    emit(Tok::ERROR, lex);
                    break;
                }
                moveTo(p);
                emit(Tok::INT_LIT, lex);
                break;
            }
            case RuleKind::CHAR:
                emit(Tok::CHAR_LIT, std::string(tok, m));
                moveTo(m);
                break;
            case RuleKind::BAD_CHAR:
                error("unterminated character literal");
                emit(Tok::ERROR, std::string(tok, m));
                moveTo(m);
                break;
            case RuleKind::STRING:
                emit(Tok::STRING_LIT, decode(tok + 1, m - 1));
                moveTo(m);
                break;
            case RuleKind::BAD_STRING:
                error("unterminated string literal");
                emit(Tok::STRING_LIT, decode(tok + 1, m));
                moveTo(m);
                break;
            case RuleKind::ANY:
                error(std::string("unexpected character '") + *tok + "'");
                emit(Tok::ERROR, std::string(1, *tok));
                moveTo(m);
                break;
        }
    }
}

}  // namespace minic
