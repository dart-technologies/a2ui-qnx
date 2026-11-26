// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "resmgr_frontend.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/resmgr.h>

#include <chrono>
#include <map>
#include <string>

#include "bounded_json.h"
#include "endpoint.h"

namespace a2ui_qnx {
namespace {

const a2ui::EndpointContext* g_ctx = nullptr;
a2ui::SignalRegistry* g_registry = nullptr;
VerdictLog* g_log = nullptr;
std::string g_lastSignal;

// One transaction per open: the request accumulates across writes; the first
// read computes the reply once and serves it with offset semantics. Keyed by
// OCB pointer in a side table (no custom OCB); the dispatch loop below is
// single-threaded so no locking is needed, and closeOcb erases the entry so
// a recycled OCB address can never inherit a stale transaction. (A custom
// OCB struct would not buy more: the shared attr is per-device by resmgr
// design, and the map is already keyed correctly.)
struct Transaction {
    std::string request;
    std::string reply;
    bool computed = false;
};

std::map<void*, Transaction>& transactions() {
    static std::map<void*, Transaction> txns;
    return txns;
}

constexpr std::size_t kMaxRequestBytes = 64 * 1024;
constexpr std::size_t kMaxReplyBytes = 256 * 1024;

int ioRead(resmgr_context_t* ctp, io_read_t* msg, RESMGR_OCB_T* ocb) {
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    Transaction& txn = transactions()[ocb];
    if (!txn.computed) {
        txn.reply = a2ui::driveTransaction(txn.request, *g_ctx);
        if (g_log != nullptr) {
            g_log->append(txn.request, txn.reply);
        }
        if (txn.reply.size() > kMaxReplyBytes) {
            txn.reply =
                "{\"error\":{\"category\":\"integrity\","
                "\"message\":\"reply exceeds 256KiB\"}}\n";
        }
        txn.computed = true;
        // A fresh reply always reads from zero: the writes that built the
        // request advanced the offset past its end.
        reinterpret_cast<iofunc_ocb_t*>(ocb)->offset = 0;
    }
    int ignored = 0;
    if (iofunc_read_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    // No negative guard here: unlike io_write_t, io_read_t carries nbytes
    // unsigned, so negativity is unrepresentable (a < 0 check will not even
    // compile under -Werror=type-limits).
    std::size_t nbytes = msg->i.nbytes;
    std::size_t offset = static_cast<std::size_t>(o->offset);
    std::size_t available = offset < txn.reply.size() ? txn.reply.size() - offset : 0;
    std::size_t count = std::min<std::size_t>(static_cast<std::size_t>(nbytes), available);
    // The STATUS carries the byte count (as for _IO_WRITE): the client trusts
    // it, not the message length.
    MsgReply(ctp->rcvid, static_cast<int>(count), txn.reply.data() + offset, count);
    o->offset += static_cast<off_t>(count);
    o->attr->nbytes = static_cast<off_t>(txn.reply.size());
    return _RESMGR_NOREPLY;
}

int ioWrite(resmgr_context_t* ctp, io_write_t* msg, RESMGR_OCB_T* ocb) {
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    // Take the byte count from the wire, not from verify: iofunc_write_verify
    // reports EOK but zeroes nbytes for this char device (observed). The
    // 64 KiB cap below is the real bound.
    // nbytes is unsigned on the wire struct: negativity is unrepresentable,
    // so the cap below (not a sign check) is the guard.
    std::size_t nbytes = msg->i.nbytes;
    int ignored = 0;
    if (iofunc_write_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    Transaction& txn = transactions()[ocb];
    if (txn.computed) {
        // A write after a completed transaction starts a new one: reset the
        // accumulated request first, or the new bytes concatenate onto the
        // old request and parse as garbage.
        txn.request.clear();
        txn.reply.clear();
        txn.computed = false;
    }
    if (txn.request.size() + nbytes > kMaxRequestBytes) {
        return EFBIG;
    }
    std::string chunk(nbytes, '\0');
    if (nbytes > 0 &&
        resmgr_msgread(ctp, chunk.data(), static_cast<int>(nbytes), sizeof(msg->i)) == -1) {
        return errno;
    }
    txn.request.append(chunk);
    txn.computed = false;
    txn.reply.clear();
    o->offset += static_cast<off_t>(nbytes);
    // The status carries the byte count for _IO_WRITE.
    MsgReply(ctp->rcvid, static_cast<int>(nbytes), nullptr, 0);
    return _RESMGR_NOREPLY;
}

int closeOcb(resmgr_context_t* ctp, void* reserved, RESMGR_OCB_T* ocb) {
    transactions().erase(ocb);
    return iofunc_close_ocb_default(ctp, reserved, reinterpret_cast<iofunc_ocb_t*>(ocb));
}

constexpr std::size_t kMaxSignalBytes = 4 * 1024;

bool parseSignalUpdate(const a2ui::Json& wire, std::string& display, int& mask,
                       a2ui::RestrictionsSource& source, int& maxString, int& maxItems,
                       int& maxDepth, int64_t& staleNs) {
    if (!wire.is_object() || !wire.contains("display") || !wire["display"].is_string() ||
        !wire.contains("mask") || !wire["mask"].is_number_integer() ||
        !wire.contains("source") || !wire["source"].is_string()) {
        return false;
    }
    int rawMask = wire["mask"].get<int>();
    if (rawMask < 0) {
        return false;
    }
    const std::string& name = wire["source"].get<std::string>();
    if (name == "delivered") {
        source = a2ui::RestrictionsSource::Delivered;
    } else if (name == "disconnected") {
        source = a2ui::RestrictionsSource::Disconnected;
    } else if (name == "demo") {
        source = a2ui::RestrictionsSource::Demo;
    } else {
        return false;
    }
    auto optInt = [&](const char* key, int& out) {
        if (!wire.contains(key)) {
            out = 0;
            return true;
        }
        if (!wire[key].is_number_integer()) {
            return false;
        }
        out = wire[key].get<int>();
        return true;
    };
    int staleMs = 0;
    if (!optInt("maxString", maxString) || !optInt("maxItems", maxItems) ||
        !optInt("maxDepth", maxDepth) || !optInt("maxStalenessMs", staleMs) || staleMs < 0) {
        return false;
    }
    display = wire["display"].get<std::string>();
    mask = rawMask;
    staleNs = static_cast<int64_t>(staleMs) * 1000000;
    return true;
}

int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int ioSignalWrite(resmgr_context_t* ctp, io_write_t* msg, RESMGR_OCB_T* ocb) {
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    std::size_t nbytes = msg->i.nbytes;
    if (nbytes > kMaxSignalBytes) {
        return EINVAL;
    }
    int ignored = 0;
    if (iofunc_write_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    // One write is one complete update (no accumulation: concatenating two
    // readings would merge them into garbage).
    std::string text(nbytes, '\0');
    if (nbytes > 0 &&
        resmgr_msgread(ctp, text.data(), static_cast<int>(nbytes), sizeof(msg->i)) == -1) {
        return errno;
    }
    a2ui::Json wire;
    try {
        wire = a2ui::BoundedJsonParser::parse(text);
    } catch (const std::exception&) {
        return EINVAL;
    }
    std::string display;
    int mask = 0, maxString = 0, maxItems = 0, maxDepth = 0;
    int64_t staleNs = 0;
    a2ui::RestrictionsSource source = a2ui::RestrictionsSource::NeverDelivered;
    if (g_registry == nullptr ||
        !parseSignalUpdate(wire, display, mask, source, maxString, maxItems, maxDepth,
                           staleNs)) {
        return EINVAL;
    }
    g_registry->update(display, mask, source, maxString, maxItems, maxDepth, steadyNs(),
                       staleNs);
    g_lastSignal = wire.dump() + "\n";
    MsgReply(ctp->rcvid, static_cast<int>(nbytes), nullptr, 0);
    return _RESMGR_NOREPLY;
}

int ioSignalRead(resmgr_context_t* ctp, io_read_t* msg, RESMGR_OCB_T* ocb) {
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    int ignored = 0;
    if (iofunc_read_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    std::size_t nbytes = msg->i.nbytes;
    std::size_t offset = static_cast<std::size_t>(o->offset);
    std::size_t available =
        offset < g_lastSignal.size() ? g_lastSignal.size() - offset : 0;
    std::size_t count = std::min(nbytes, available);
    MsgReply(ctp->rcvid, static_cast<int>(count), g_lastSignal.data() + offset, count);
    o->offset += static_cast<off_t>(count);
    o->attr->nbytes = static_cast<off_t>(g_lastSignal.size());
    return _RESMGR_NOREPLY;
}

}  // namespace

int runResmgrFrontend(const a2ui::EndpointContext& ctx, const std::string& signalPath,
                      VerdictLog* log) {
    g_ctx = &ctx;
    g_registry = ctx.signals;
    g_log = log;
    dispatch_t* dpp = dispatch_create();
    if (dpp == nullptr) {
        fprintf(stderr, "a2uid: dispatch_create failed: %s\n", strerror(errno));
        return 1;
    }

    resmgr_connect_funcs_t connectFuncs;
    resmgr_io_funcs_t ioFuncs;
    iofunc_attr_t attr;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connectFuncs, _RESMGR_IO_NFUNCS, &ioFuncs);
    iofunc_attr_init(&attr, S_IFCHR | 0660, nullptr, nullptr);
    ioFuncs.read = ioRead;
    ioFuncs.write = ioWrite;
    ioFuncs.close_ocb = closeOcb;

    int id = resmgr_attach(dpp, nullptr, "/dev/a2ui", _FTYPE_ANY, 0, &connectFuncs, &ioFuncs,
                           &attr);
    if (id == -1) {
        fprintf(stderr, "a2uid: resmgr_attach(/dev/a2ui) failed: %s\n", strerror(errno));
        return 1;
    }
    printf("a2uid: resmgr frontend attached at /dev/a2ui\n");

    resmgr_connect_funcs_t signalConnectFuncs;
    resmgr_io_funcs_t signalIoFuncs;
    iofunc_attr_t signalAttr;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &signalConnectFuncs, _RESMGR_IO_NFUNCS,
                     &signalIoFuncs);
    iofunc_attr_init(&signalAttr, S_IFCHR | 0600, nullptr, nullptr);
    signalIoFuncs.read = ioSignalRead;
    signalIoFuncs.write = ioSignalWrite;
    int signalId =
        resmgr_attach(dpp, nullptr, signalPath.c_str(), _FTYPE_ANY, 0, &signalConnectFuncs,
                      &signalIoFuncs, &signalAttr);
    if (signalId == -1) {
        fprintf(stderr, "a2uid: resmgr_attach(%s) failed: %s\n", signalPath.c_str(),
                strerror(errno));
        return 1;
    }
    printf("a2uid: signal seam attached at %s\n", signalPath.c_str());
    fflush(stdout);

    dispatch_context_t* ctp = dispatch_context_alloc(dpp);
    if (ctp == nullptr) {
        fprintf(stderr, "a2uid: dispatch_context_alloc failed\n");
        return 1;
    }
    for (;;) {
        if (dispatch_block(ctp) == nullptr) {
            fprintf(stderr, "a2uid: dispatch_block failed: %s\n", strerror(errno));
            return 1;
        }
        dispatch_handler(ctp);
    }
    return 0;
}

}  // namespace a2ui_qnx
