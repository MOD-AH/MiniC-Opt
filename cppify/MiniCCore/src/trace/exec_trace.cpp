// Cppify — Dry Run execution trace. See include/exec_trace.h.
#include "exec_trace.h"
#include "trace_json.h"

#include <cmath>
#include <cstdio>

namespace minic {

namespace {
// Enough for a Variables table; the length says how many were left out.
constexpr size_t kMaxItems = 64;
}

void DryRunRecorder::begin(const char* kind, bool counted) {
    flushOutput();
    if (counted && seq_ >= limit_) throw LimitReached{};
    out_ << "{\"seq\":" << seq_++ << ",\"kind\":\"" << kind << '"';
}

void DryRunRecorder::flushOutput() {
    if (pendingOutput_.empty()) return;
    std::string text;
    text.swap(pendingOutput_);
    // Output is part of what the run did, so it is written even at the limit.
    out_ << "{\"seq\":" << seq_++ << ",\"kind\":\"output\",\"text\":";
    writeJsonString(out_, text);
    out_ << "}\n";
}

void DryRunRecorder::writeValue(const Value& v) {
    switch (v.kind) {
        case Value::Kind::INT: out_ << v.ival; return;
        case Value::Kind::FLOAT:
            // JSON has no inf or nan; a string keeps the value readable.
            if (!std::isfinite(v.fval)) { writeJsonString(out_, std::isnan(v.fval) ? "nan" : (v.fval > 0 ? "inf" : "-inf")); return; }
            {
                char buf[40];
                std::snprintf(buf, sizeof buf, "%.17g", v.fval);
                out_ << buf;
            }
            return;
        case Value::Kind::STRING: writeJsonString(out_, v.sval); return;
        case Value::Kind::ARRAY: {
            // Two pointers into one array get the same id.
            auto [it, fresh] = objectIds_.try_emplace(v.arr.get(), static_cast<long long>(objectIds_.size()) + 1);
            (void)fresh;
            out_ << "{\"ptr\":" << it->second << ",\"off\":" << v.off << '}';
            return;
        }
    }
}

void DryRunRecorder::runStart(const std::string& engine, const std::string& session, const std::string& entry) {
    begin("run_start", false);
    out_ << ",\"engine\":";
    writeJsonString(out_, engine);
    out_ << ",\"session\":";
    writeJsonString(out_, session);
    out_ << ",\"entry\":";
    writeJsonString(out_, entry);
    out_ << ",\"limit\":" << limit_ << "}\n";
}

void DryRunRecorder::step(int line, int col, const std::string& func, int depth, const std::vector<VarView>& vars) {
    begin("step");
    ++steps_;
    lastLine_ = line;
    out_ << ",\"line\":" << line << ",\"col\":" << col << ",\"func\":";
    writeJsonString(out_, func);
    out_ << ",\"depth\":" << depth << ",\"vars\":[";
    for (size_t i = 0; i < vars.size(); ++i) {
        const VarView& v = vars[i];
        if (i) out_ << ',';
        out_ << "{\"name\":";
        writeJsonString(out_, v.name);
        if (v.global) out_ << ",\"global\":true";
        if (v.aggregate && v.slots) {
            out_ << ",\"len\":" << v.slots->size() << ",\"items\":[";
            for (size_t k = 0; k < v.slots->size() && k < kMaxItems; ++k) {
                if (k) out_ << ',';
                writeValue((*v.slots)[k]);
            }
            out_ << ']';
        } else {
            out_ << ",\"value\":";
            writeValue(v.value);
        }
        out_ << '}';
    }
    out_ << "]}\n";
}

void DryRunRecorder::branch(int line, bool taken) {
    begin("branch");
    out_ << ",\"line\":" << line << ",\"taken\":" << (taken ? "true" : "false") << "}\n";
}

void DryRunRecorder::call(const std::string& func, const std::vector<Value>& args, int depth) {
    begin("call");
    out_ << ",\"func\":";
    writeJsonString(out_, func);
    out_ << ",\"depth\":" << depth << ",\"args\":[";
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out_ << ',';
        writeValue(args[i]);
    }
    out_ << "]}\n";
}

void DryRunRecorder::ret(const std::string& func, const Value& value, int depth) {
    begin("return");
    out_ << ",\"func\":";
    writeJsonString(out_, func);
    out_ << ",\"depth\":" << depth << ",\"value\":";
    writeValue(value);
    out_ << "}\n";
}

// An error and the end of the run are written whatever the limit: without
// them the reader could not tell a stopped run from a cut-off file.
void DryRunRecorder::error(const std::string& message) {
    begin("error", false);
    out_ << ",\"message\":";
    writeJsonString(out_, message);
    out_ << ",\"line\":" << lastLine_ << "}\n";
}

void DryRunRecorder::finish(const char* status, const Value* value) {
    begin("end", false);
    out_ << ",\"status\":\"" << status << "\",\"value\":";
    if (value) writeValue(*value); else out_ << "null";
    out_ << ",\"steps\":" << steps_ << "}\n";
    out_.flush();
}

}  // namespace minic
