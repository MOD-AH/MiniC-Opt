// Cppify — native AArch64 (Apple ARM64, Mach-O) back end (roadmap Phase 6)
//
// Translates optimized IR into an assembly file that `cc` turns into a real
// executable, linked with runtime/minic_rt.cpp (build/libminicrt.a).
//
// The machine model is the IR's own, so native code and the interpreter can
// be compared output for output:
//   * every value is one 8-byte slot: an integer (already wrapped to its C
//     width, as IntTy says), a double's bits, or a pointer;
//   * a pointer is a SLOT INDEX into one arena, not a byte address. The IR
//     already scales pointer arithmetic by element size in slots, so
//     `p + 1` is a plain integer add, and every load or store is
//     `[x28, index, lsl #3]` with x28 holding the arena's base address;
//   * library calls (printf, strlen, malloc...) go through minic_rt_call,
//     which runs the interpreter's own implementation of them.
//
// Phase 6 was deliberately naive: every IR name in a stack slot, each quad
// load, operate, store. Phase 8 keeps local names in registers (linear scan).
#pragma once
#include "ir.h"
#include <string>
#include <vector>

namespace minic {

// What a name holds. The IR is untyped, so this is reconstructed from the
// names IRGen recorded plus inference over the quads (see arm64.cpp).
enum class ValKind : unsigned char { INT, FLOAT, PTR, STR };

// Phase 8.1: one live interval per local name (a temporary, or a variable
// whose name has '#'), over quad positions. start..end is the hull of every
// position where the name is written, read, or live, so a hole in the middle
// is still covered: conservative, as in Poletto & Sarkar's linear scan.
// Position -1 is the prologue: parameters, and names that some path reads
// before writing (the interpreter reads those as 0).
// crossesCall: some quad that branches to a C function (CALL, ALLOC_ARRAY,
// COPY_BLOCK) lies strictly inside, so the value must survive that call.
struct LiveInterval {
    std::string name;
    int start = 0, end = 0;
    bool crossesCall = false;
};
// Sorted by (start, name).
std::vector<LiveInterval> liveIntervals(const IRFunction& fn);

// Assembly text for the whole program, ready for `cc file.s libminicrt.a`.
// Throws std::runtime_error for IR it cannot lower (reported, never guessed).
// Explorer choices for the back end (--isel=, --regalloc=); the defaults
// are what Phases 7-8 built.
struct Arm64Options {
    std::string isel = "standard";     // naive, standard, dragon, munch, dp
    std::string regalloc = "linear";   // none, local, usage, linear, graph
    bool checks = false;               // --native-checks: array bounds, as the interpreter checks them
    bool release = true;               // 10.2: free a call's arena memory at return when nothing escapes; --no-native-release turns it off
};
// Roadmap 11.4: what register allocation decided, for the app's Registers
// view. One entry per live interval of a function (8.1), with where its value
// lives: a register, or "" for its frame slot (spilled, or not allocated).
struct AllocatedInterval {
    std::string name;
    int start = 0, end = 0;   // quad positions; -1 is the prologue
    bool crossesCall = false;
    std::string reg;
};
struct FunctionAllocation {
    std::string function;     // "<globals>" for the global initializer
    std::string method;       // the --regalloc choice, or "dragon" (caches per block itself)
    int quads = 0;
    std::vector<AllocatedInterval> intervals;
};
// allocation: when given, receives one FunctionAllocation per function.
std::string emitArm64(const IRProgram& program, const Arm64Options& options = {},
                      std::vector<FunctionAllocation>* allocation = nullptr);

}  // namespace minic
