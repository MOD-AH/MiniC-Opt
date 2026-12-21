// Cppify — runtime for native executables (roadmap 6.x)
//
// Linked into every program `minic --compile` builds, as build/libminicrt.a
// together with the interpreter (src/interp/interp.cpp).
//
// Memory is one arena of 8-byte slots; a pointer is a slot index into it, so
// slot 0 is never handed out and 0 stays NULL. Allocation bumps minic_top.
// Roadmap 10.2: a function the back end proves leaves nothing reachable saves
// minic_top on entry and writes it back on return, which frees everything the
// call allocated (docs/native_memory.md). Memory reachable after a call, such
// as a returned local array or string literal, is never freed that way.
//
// Library calls run the interpreter's own Interp::callBuiltin, so printf,
// scanf and the string functions behave exactly as under --run. The arrays a
// call's pointer arguments point into are copied into interpreter arrays for
// the call and copied back afterwards; an array the call returns that was not
// one of those (malloc, strdup, realloc) is copied into fresh arena storage.
#include "interp.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <sys/mman.h>

using namespace minic;

extern "C" {
long long* minic_arena = nullptr;        // read by the generated _minic_entry into x28
long long minic_top = 1;                 // next free slot (0 is NULL); saved and restored by generated code (10.2)
extern long long minic_main_kind;        // emitted by the back end: 1 if main returns double
extern long long minic_checks;           // emitted by the back end: 1 under --native-checks
long long minic_entry();                 // emitted by the back end
}

namespace {

const long long kArenaSlots = 1LL << 30;   // 8 GiB reserved; pages are committed on first use
// Roadmap 10.1, --native-checks: right after the arena, a shadow table with
// one slot per arena slot holding the start of the allocation that slot
// belongs to (0: none). Generated code finds it at x28 + kArenaSlots slots.
std::map<long long, long long> allocs;     // start slot -> size in slots; entries at or above minic_top are dead
long long highWater = 1;                   // every slot below this has been handed out at some time
Interp interp;
// Set when main() starts the program; finish() reports the time since then to
// the file MINIC_RT_TIMING names (roadmap 9.2: the app's Benchmark view).
std::chrono::steady_clock::time_point started;

enum Kind { K_INT = 0, K_FLOAT = 1, K_PTR = 2, K_STR = 3 };

[[noreturn]] void fail(const std::string& msg) {
    std::cout.flush();
    std::cerr << "minic: runtime error: " << msg << "\n";
    std::exit(1);
}

[[noreturn]] void finish(const Value& result) {
    if (const char* path = std::getenv("MINIC_RT_TIMING")) {
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        if (FILE* f = std::fopen(path, "w")) { std::fprintf(f, "%.6f\n", ms); std::fclose(f); }
    }
    if (result.kind == Value::Kind::FLOAT) std::cout << result.fval << "\n";
    else                                    std::cout << result.ival << "\n";
    std::cout.flush();
    std::exit(0);
}

// Test-only (10.2): MINIC_RT_ARENA_SLOTS caps how far minic_top may grow, so
// a test can show memory is given back without touching gigabytes. It caps
// use, not the reservation: the shadow table stays at x28 + kArenaSlots slots.
long long arenaLimit() {
    static const long long limit = [] {
        const char* e = std::getenv("MINIC_RT_ARENA_SLOTS");
        long long v = e ? std::atoll(e) : 0;
        return v > 0 && v < kArenaSlots ? v : kArenaSlots;
    }();
    return limit;
}

// Allocation is a bump, so once generated code lowers minic_top every
// allocation starting at or above it is dead. Dropped lazily, before the map is used.
void trimDead() { allocs.erase(allocs.lower_bound(minic_top), allocs.end()); }

// Each allocation is [header: n][n slots]: the header slot holds the length,
// which --native-checks reads. Under checks, the shadow entries of its slots
// and of the slot one past its end (the next header) name its start, so a
// pointer one past the end still belongs to its own array, as in the
// interpreter.
long long alloc(long long n) {
    if (n < 0) n = 0;
    long long size = n > 0 ? n : 1;          // distinct starts, even for empty arrays
    if (minic_top + 1 + size + 1 > arenaLimit()) fail("out of memory (native arena exhausted)");
    trimDead();
    long long start = minic_top + 1;
    minic_arena[minic_top] = n;
    minic_top = start + size;
    // Fresh mmap pages are zero, and the back end relies on that (it skips the
    // zero-filling stores after an allocation); reused slots must match.
    if (start < highWater)
        std::memset(minic_arena + start, 0, static_cast<size_t>(std::min(minic_top, highWater) - start) * 8);
    if (minic_top > highWater) highWater = minic_top;
    allocs[start] = n;
    if (minic_checks)
        for (long long s = start; s <= start + n; ++s) minic_arena[kArenaSlots + s] = start;
    return start;
}

// The allocation a slot index points into (one past the end counts).
std::map<long long, long long>::iterator owner(long long p) {
    trimDead();
    auto it = allocs.upper_bound(p);
    if (it == allocs.begin()) return allocs.end();
    --it;
    return p <= it->first + it->second ? it : allocs.end();
}

double asD(long long bits) { double d; std::memcpy(&d, &bits, 8); return d; }
long long bitsOf(double d) { long long b; std::memcpy(&b, &d, 8); return b; }

long long toBits(const Value& v, long long want) {
    if (want == K_FLOAT) return bitsOf(v.kind == Value::Kind::FLOAT ? v.fval : static_cast<double>(v.ival));
    if (v.kind == Value::Kind::FLOAT) return static_cast<long long>(v.fval);
    return v.ival;
}

}  // namespace

extern "C" {

long long minic_rt_alloc(long long n) { return alloc(n); }

void minic_rt_trap(long long code) {
    switch (code) {
        case 1: fail("division by zero");
        case 2: fail("modulo by zero");
        case 3: fail("shift count out of range");
        case 4: fail("null pointer dereference");
        case 5: fail("array index out of bounds");
        default: fail("internal error: unknown trap " + std::to_string(code));
    }
}

void minic_rt_copyblock(long long dst, long long src, long long n) {
    if (dst == 0 || src == 0) fail("null pointer dereference");
    if (n <= 0) return;
    auto d = owner(dst), s = owner(src);
    if (d == allocs.end() || s == allocs.end() ||
        dst + n > d->first + d->second || src + n > s->first + s->second)
        fail("array index out of bounds");
    std::memmove(minic_arena + dst, minic_arena + src, static_cast<size_t>(n) * 8);
}

// args: argc pairs of (bits, kind). Returns the result's bits in `want` kind.
long long minic_rt_call(const char* name, const long long* args, long long argc, long long want) {
    struct Copied { long long start; std::shared_ptr<std::vector<Value>> vec; };
    std::vector<Copied> copied;
    std::vector<Value> vals;
    for (long long i = 0; i < argc; ++i) {
        long long bits = args[2 * i], kind = args[2 * i + 1];
        switch (kind) {
            case K_FLOAT: vals.push_back(Value::makeFloat(asD(bits))); break;
            case K_STR:   vals.push_back(Value::makeString(reinterpret_cast<const char*>(bits))); break;
            case K_PTR: {
                auto it = bits == 0 ? allocs.end() : owner(bits);
                if (it == allocs.end()) { vals.push_back(Value::makeInt(bits)); break; }   // NULL or wild
                std::shared_ptr<std::vector<Value>> vec;
                for (auto& c : copied) if (c.start == it->first) vec = c.vec;
                if (!vec) {
                    vec = std::make_shared<std::vector<Value>>(static_cast<size_t>(it->second));
                    for (long long k = 0; k < it->second; ++k) (*vec)[static_cast<size_t>(k)] = Value::makeInt(minic_arena[it->first + k]);
                    copied.push_back({it->first, vec});
                }
                Value v = Value::makeArray(vec);
                v.off = bits - it->first;
                vals.push_back(v);
                break;
            }
            default: vals.push_back(Value::makeInt(bits)); break;
        }
    }

    Value r;
    try {
        r = interp.callBuiltin(name, vals);
    } catch (const Interp::RuntimeError& e) {
        fail(e.message);
    } catch (const Interp::ProgramExit& e) {
        finish(Value::makeInt(e.code));   // exit(n): what --run prints for it
    }

    auto slotOfValue = [&](const Value& v) -> long long {
        for (auto& c : copied) if (c.vec == v.arr) return c.start + v.off;
        return -1;
    };
    for (auto& c : copied)
        for (size_t k = 0; k < c.vec->size(); ++k) {
            const Value& v = (*c.vec)[k];
            long long b = v.kind == Value::Kind::FLOAT ? bitsOf(v.fval)
                        : v.kind == Value::Kind::ARRAY ? slotOfValue(v) : v.ival;
            minic_arena[c.start + static_cast<long long>(k)] = b;
        }

    if (r.kind == Value::Kind::ARRAY) {
        long long at = slotOfValue(r);
        if (at >= 0) return at;
        long long start = alloc(static_cast<long long>(r.arr->size()));   // malloc, strdup, realloc
        for (size_t k = 0; k < r.arr->size(); ++k) {
            const Value& v = (*r.arr)[k];
            minic_arena[start + static_cast<long long>(k)] = v.kind == Value::Kind::FLOAT ? bitsOf(v.fval) : v.ival;
        }
        return start + r.off;
    }
    return toBits(r, want);
}

}  // extern "C"

int main() {
    // The arena, and (for --native-checks) its shadow table right after it.
    void* mem = mmap(nullptr, static_cast<size_t>(2 * kArenaSlots) * 8, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (mem == MAP_FAILED) { std::cerr << "minic: runtime error: cannot reserve the arena\n"; return 1; }
    minic_arena = static_cast<long long*>(mem);
    started = std::chrono::steady_clock::now();
    long long bits = minic_entry();
    finish(minic_main_kind == 1 ? Value::makeFloat(asD(bits)) : Value::makeInt(bits));
}
