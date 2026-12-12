// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "bounded_json.h"

#include <cstdint>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "protocol_exception.h"

namespace a2ui {
namespace {

// nlohmann diagnostics quote raw input bytes ("last read: '...'"), which a
// hostile request fills with invalid UTF-8. Downstream the message embeds
// into error replies that must dump as JSON — raw bytes would throw from
// the renderer and kill the daemon. Sanitize to printable ASCII at capture.
std::string sanitizeDiagnostic(const std::string& what) {
    std::string out;
    out.reserve(what.size());
    for (unsigned char c : what) {
        out += (c == '\t' || c == '\n' || (c >= 0x20 && c <= 0x7e))
                   ? static_cast<char>(c)
                   : '?';
    }
    return out;
}

using Sax = nlohmann::json_sax<Json>;

class Handler : public Sax {
  public:
    explicit Handler(const JsonLimits& limits) : limits_(limits) {}

    const std::string& error() const { return error_; }
    Json takeRoot() { return std::move(root_); }

    bool null() override { return scalar(Json(nullptr)); }
    bool boolean(bool v) override { return scalar(Json(v)); }
    bool number_integer(Json::number_integer_t v) override {
        // Wire integers must fit int32 (masks, counts, budgets): anything
        // wider is rejected here as Malformed rather than surfacing later
        // as an out_of_range integrity error from get<int>().
        if (v < std::numeric_limits<int32_t>::min() ||
            v > std::numeric_limits<int32_t>::max()) {
            return fail("integer out of range");
        }
        return scalar(Json(v));
    }
    bool number_unsigned(Json::number_unsigned_t v) override {
        if (v > static_cast<Json::number_unsigned_t>(std::numeric_limits<int32_t>::max())) {
            return fail("integer out of range");
        }
        return scalar(Json(v));
    }
    bool number_float(Json::number_float_t v, const std::string&) override {
        return scalar(Json(v));
    }
    bool string(std::string& v) override {
        if (v.size() > limits_.maxStringBytes) {
            return fail("string too long");
        }
        return scalar(Json(v));
    }
    bool binary(Json::binary_t&) override { return fail("binary unsupported"); }

    bool start_object(std::size_t) override {
        if (!enter()) {
            return false;
        }
        stack_.push_back(Frame{Json::object(), {}, ""});
        return true;
    }
    bool key(std::string& v) override {
        if (v.size() > limits_.maxStringBytes) {
            return fail("key too long");
        }
        Frame& top = stack_.back();
        if (top.keys.size() >= limits_.maxKeysPerObject) {
            return fail("too many keys");
        }
        if (!top.keys.insert(v).second) {
            return fail("duplicate key");
        }
        top.pendingKey = v;
        return true;
    }
    bool end_object() override {
        Json done = std::move(stack_.back().value);
        stack_.pop_back();
        return emit(std::move(done));
    }
    bool start_array(std::size_t) override {
        if (!enter()) {
            return false;
        }
        stack_.push_back(Frame{Json::array(), {}, ""});
        return true;
    }
    bool end_array() override {
        Json done = std::move(stack_.back().value);
        stack_.pop_back();
        return emit(std::move(done));
    }
    bool parse_error(std::size_t, const std::string&,
                   const nlohmann::detail::exception& ex) override {
        // Keep the nlohmann diagnostic (position + offending token): a bare
        // "rejected" sends developers hunting for which byte failed.
        // Sanitized: the raw "last read" bytes may be hostile non-UTF-8.
        return fail(sanitizeDiagnostic(ex.what()).c_str());
    }

  private:
    struct Frame {
        Json value;
        std::unordered_set<std::string> keys;
        // The key awaiting its value. Lives in the frame (not the handler):
        // a nested object's keys must not clobber its parent's.
        std::string pendingKey;
    };

    bool enter() {
        if (stack_.size() >= limits_.maxDepth) {
            return fail("too deep");
        }
        return countNode();
    }
    bool scalar(Json v) {
        if (!countNode()) {
            return false;
        }
        return emit(std::move(v));
    }
    bool countNode() {
        if (++nodes_ > limits_.maxNodes) {
            return fail("too many nodes");
        }
        return true;
    }
    bool emit(Json v) {
        if (stack_.empty()) {
            root_ = std::move(v);
            return true;
        }
        Frame& top = stack_.back();
        if (top.value.is_object()) {
            top.value[std::move(top.pendingKey)] = std::move(v);
        } else {
            top.value.push_back(std::move(v));
        }
        return true;
    }
    bool fail(const char* what) {
        if (error_.empty()) {
            error_ = what;
        }
        return false;
    }

    const JsonLimits& limits_;
    std::vector<Frame> stack_;
    std::size_t nodes_ = 0;
    std::string error_;
    Json root_ = Json(nullptr);
};

}  // namespace

Json BoundedJsonParser::parse(const std::string& input, const JsonLimits& limits) {
    if (input.size() > limits.maxBytes) {
        throw ProtocolException(ProtocolCategory::Malformed, "request too large");
    }
    // The SAX lexer treats a raw NUL as EOF, even inside a length-delimited buffer.
    if (input.find('\0') != std::string::npos) {
        throw ProtocolException(ProtocolCategory::Malformed, "raw NUL in JSON input");
    }
    Handler handler(limits);
    // sax_parse throws parse_error on invalid JSON syntax; a false return
    // means this handler rejected a budget (error_ names it).
    if (!Json::sax_parse(input, &handler)) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                handler.error().empty() ? "rejected" : handler.error());
    }
    return handler.takeRoot();
}

}  // namespace a2ui
