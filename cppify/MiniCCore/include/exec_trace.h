// Cppify — Dry Run execution trace (roadmap Phase C)
//
// An interpreter with an ExecObserver attached reports what it executes, as
// it executes it; with none attached (the default) it runs as before, at the
// cost of one null check per statement or quad.
//
// DryRunRecorder turns those reports into one JSON object per line, each
// with `seq`, counting up from 0, so a reader can see a gap. The app runs
// the program to the end (or to the limit) and then lets the user move
// through the recording; nothing is replayed or re-executed.
//
// Event kinds, in the order a run produces them:
//   run_start  engine, session, entry, limit
//   step       line, col, func, depth, vars    a statement (AST) or quad starts
//   branch     line, taken                      a condition was decided (AST)
//   call       func, args, depth                after the arguments are bound
//   return     func, value, depth               before the frame goes away
//   output     text                             what the program wrote to stdout
//   error      message, line                    a runtime error stopped the run
//   end        status, value, steps             always the last event
// `status` is "finished", "error" or "truncated". "truncated" means the
// limit stopped the run: the recording is a prefix, not the whole run.
#pragma once
#include "interp.h"

#include <ostream>
#include <streambuf>
#include <string>
#include <unordered_map>
#include <vector>

namespace minic {

// A variable as a Dry Run shows it: a scalar's value, or the slots of an
// array or struct (`aggregate`).
struct VarView {
    std::string name;
    bool global = false;
    bool aggregate = false;
    Value value;                       // scalar
    const std::vector<Value>* slots = nullptr;   // aggregate
};

class ExecObserver {
public:
    virtual ~ExecObserver() = default;
    virtual void step(int line, int col, const std::string& func, int depth, const std::vector<VarView>& vars) = 0;
    virtual void branch(int line, bool taken) = 0;
    virtual void call(const std::string& func, const std::vector<Value>& args, int depth) = 0;
    virtual void ret(const std::string& func, const Value& value, int depth) = 0;
};

class DryRunRecorder : public ExecObserver {
public:
    // Thrown from an event once `limit` events have been written. It unwinds
    // the interpreter, which is what stops a program that would never end.
    struct LimitReached {};

    DryRunRecorder(std::ostream& out, long long limit) : out_(out), limit_(limit) {}

    void runStart(const std::string& engine, const std::string& session, const std::string& entry);
    void step(int line, int col, const std::string& func, int depth, const std::vector<VarView>& vars) override;
    void branch(int line, bool taken) override;
    void call(const std::string& func, const std::vector<Value>& args, int depth) override;
    void ret(const std::string& func, const Value& value, int depth) override;
    void error(const std::string& message);
    void finish(const char* status, const Value* value);

    // Program output arrives through OutputTap. It is held until the next
    // event, so a statement's output follows its step and nothing is thrown
    // from inside a stream buffer (std::ostream would swallow it).
    void appendOutput(const char* s, std::streamsize n) { pendingOutput_.append(s, static_cast<size_t>(n)); }

private:
    std::ostream& out_;
    long long limit_;
    long long seq_ = 0;
    long long steps_ = 0;
    int lastLine_ = 0;
    std::string pendingOutput_;
    std::unordered_map<const void*, long long> objectIds_;   // a stable id per array object

    void begin(const char* kind, bool counted = true);
    void flushOutput();
    void writeValue(const Value& v);
};

// Installed over std::cout during a Dry Run: everything the program prints
// becomes `output` events instead of reaching stdout, which carries the
// events themselves.
class OutputTap : public std::streambuf {
public:
    explicit OutputTap(DryRunRecorder& rec) : rec_(rec) {}

protected:
    std::streamsize xsputn(const char* s, std::streamsize n) override { rec_.appendOutput(s, n); return n; }
    int_type overflow(int_type ch) override {
        if (ch != traits_type::eof()) { char c = static_cast<char>(ch); rec_.appendOutput(&c, 1); }
        return traits_type::not_eof(ch);
    }

private:
    DryRunRecorder& rec_;
};

}  // namespace minic
