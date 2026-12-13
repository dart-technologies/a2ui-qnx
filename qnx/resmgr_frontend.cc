// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "resmgr_frontend.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/neutrino.h>
#include <sys/resmgr.h>

#include <chrono>
#include <map>
#include <string>
#include <utility>

#include "bounded_json.h"
#include "endpoint.h"
#include "signal_parse.h"
#include "transaction_server.h"
#ifdef A2UI_SECPOL
#include "request_permission.h"
#endif

namespace a2ui_qnx {
namespace {

const a2ui::EndpointContext* g_ctx = nullptr;
a2ui::SignalRegistry* g_registry = nullptr;
VerdictLog* g_log = nullptr;
std::string g_lastSignal;
std::map<void*, std::string> g_voiceReplies;
#ifdef A2UI_SECPOL
RequestPermission proposalPermission;
RequestPermission signalPermission;

int attachDevice(dispatch_t* dpp, const char* path, const resmgr_connect_funcs_t* connectFuncs,
                 const resmgr_io_funcs_t* ioFuncs, iofunc_attr_t* attr) {
    bool permsSet = false;
    int id = secpol_resmgr_attach(nullptr, dpp, nullptr, path, _FTYPE_ANY, 0, connectFuncs,
                                  ioFuncs, attr, &permsSet);
    if (id != -1 && (!permsSet || attr->uid != 0 || attr->gid == 0 ||
                     (attr->mode & 07777) != 0660)) {
        errno = EPERM;
        return -1;
    }
    return id;
}
#else
int attachDevice(dispatch_t* dpp, const char* path, const resmgr_connect_funcs_t* connectFuncs,
                 const resmgr_io_funcs_t* ioFuncs, iofunc_attr_t* attr) {
    return resmgr_attach(dpp, nullptr, path, _FTYPE_ANY, 0, connectFuncs, ioFuncs, attr);
}
#endif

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
    // Set when a chunk overflows the cap: the accumulated prefix must never
    // execute (a later read would otherwise drive a truncated surface).
    bool poisoned = false;
};

a2ui::TransactionSlots<void*, Transaction>* g_transactions = nullptr;

Transaction* acquireTransaction(resmgr_context_t* ctp, RESMGR_OCB_T* ocb) {
#ifdef A2UI_SECPOL
    struct _client_info client{};
    if (ConnectClientInfo(ctp->info.scoid, &client, 0) == -1) {
        return nullptr;
    }
    return g_transactions->acquire(ocb, client.cred.euid);
#else
    static_cast<void>(ctp);
    return g_transactions->acquire(ocb);
#endif
}

// Limits resolve as a2ui:: constants from ports/transaction_server.h.
int ioRead(resmgr_context_t* ctp, io_read_t* msg, RESMGR_OCB_T* ocb) {
#ifdef A2UI_SECPOL
    if (!proposalPermission.allows(ctp->info)) {
        return EPERM;
    }
#endif
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    auto* pending = acquireTransaction(ctp, ocb);
    if (pending == nullptr) {
        return EAGAIN;
    }
    Transaction& txn = *pending;
    if (txn.poisoned) {
        return EIO;  // overflowed transaction: close and reopen, no partial drive
    }
    if (!txn.computed) {
        auto reply = a2ui::driveTransaction(txn.request, *g_ctx);
        txn.reply = reply.size() > a2ui::kMaxReplyBytes ? a2ui::replyTooLargeError()
                                                       : std::move(reply);
        if (g_log != nullptr) {
            g_log->append(txn.request, txn.reply);  // what was sent
        }
        txn.computed = true;
        // A fresh reply always reads from zero: the writes that built the
        // request advanced the offset past its end.
        reinterpret_cast<iofunc_ocb_t*>(ocb)->offset = 0;
        // Size the device BEFORE verify runs: attr is shared across OCBs,
        // and verify may clip against a stale size another FD left behind.
        o->attr->nbytes = static_cast<off_t>(txn.reply.size());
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
    // it, not the message length. (attr->nbytes was sized at compute time
    // above; re-setting it here would flap the shared device size across
    // concurrent FDs for no benefit.)
    MsgReply(ctp->rcvid, static_cast<int>(count),
             count == 0 ? nullptr : txn.reply.data() + offset, count);
    o->offset += static_cast<off_t>(count);
    return _RESMGR_NOREPLY;
}

int ioWrite(resmgr_context_t* ctp, io_write_t* msg, RESMGR_OCB_T* ocb) {
#ifdef A2UI_SECPOL
    if (!proposalPermission.allows(ctp->info)) {
        return EPERM;
    }
#endif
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
    auto* pending = acquireTransaction(ctp, ocb);
    if (pending == nullptr) {
        return EAGAIN;
    }
    Transaction& txn = *pending;
    if (txn.computed) {
        // A write after a completed transaction starts a new one: reset the
        // accumulated request first, or the new bytes concatenate onto the
        // old request and parse as garbage.
        txn.request.clear();
        txn.reply.clear();
        txn.computed = false;
        txn.poisoned = false;
    }
    if (txn.poisoned || nbytes > a2ui::kMaxRequestBytes - txn.request.size()) {
        txn.poisoned = true;
        return EFBIG;
    }
    std::string chunk(nbytes, '\0');
    if (nbytes > 0) {
        const int received = resmgr_msgread(ctp, chunk.data(), static_cast<int>(nbytes),
                                            sizeof(msg->i));
        if (received != static_cast<int>(nbytes)) {
            txn.poisoned = true;
            return received < 0 ? errno : EIO;
        }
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
    g_transactions->erase(ocb);
    return iofunc_close_ocb_default(ctp, reserved, reinterpret_cast<iofunc_ocb_t*>(ocb));
}

// Signal cap and parser live in ports/ (transaction_server.h, signal_parse.h),
// shared with the Linux intake.
int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int ioSignalWrite(resmgr_context_t* ctp, io_write_t* msg, RESMGR_OCB_T* ocb) {
#ifdef A2UI_SECPOL
    if (!signalPermission.allows(ctp->info)) {
        return EPERM;
    }
#endif
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    std::size_t nbytes = msg->i.nbytes;
    if (nbytes > a2ui::kMaxSignalBytes) {
        return EINVAL;
    }
    int ignored = 0;
    if (iofunc_write_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    // One write is one complete update (no accumulation: concatenating two
    // readings would merge them into garbage).
    g_voiceReplies.erase(ocb);
    std::string text(nbytes, '\0');
    if (nbytes > 0) {
        const int received = resmgr_msgread(ctp, text.data(), static_cast<int>(nbytes), sizeof(msg->i));
        if (received != static_cast<int>(nbytes)) {
            return received < 0 ? errno : EIO;
        }
    }
    a2ui::Json wire;
    try {
        wire = a2ui::BoundedJsonParser::parse(text);
    } catch (const std::exception&) {
        return EINVAL;
    }
    if (wire.is_object() && wire.contains("op") && wire["op"] == "voice-invoke") {
        if (g_voiceReplies.size() >= a2ui::kMaxPendingTransactions) {
            return EAGAIN;
        }
        g_voiceReplies.emplace(ocb, a2ui::trustedVoiceInvoke(wire, *g_ctx));
        o->offset = 0;
        MsgReply(ctp->rcvid, static_cast<int>(nbytes), nullptr, 0);
        return _RESMGR_NOREPLY;
    }
    std::string display;
    int mask = 0, maxString = 0, maxItems = 0, maxDepth = 0;
    int64_t staleNs = 0;
    a2ui::RestrictionsSource source = a2ui::RestrictionsSource::NeverDelivered;
    if (g_registry == nullptr ||
        !a2ui::parseSignalUpdate(wire, display, mask, source, maxString, maxItems, maxDepth,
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
#ifdef A2UI_SECPOL
    if (!signalPermission.allows(ctp->info)) {
        return EPERM;
    }
#endif
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    int ignored = 0;
    if (iofunc_read_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    std::size_t nbytes = msg->i.nbytes;
    std::size_t offset = static_cast<std::size_t>(o->offset);
    const auto voice = g_voiceReplies.find(ocb);
    const std::string& reply = voice == g_voiceReplies.end() ? g_lastSignal : voice->second;
    std::size_t available = offset < reply.size() ? reply.size() - offset : 0;
    std::size_t count = std::min(nbytes, available);
    MsgReply(ctp->rcvid, static_cast<int>(count),
             count == 0 ? nullptr : reply.data() + offset, count);
    o->offset += static_cast<off_t>(count);
    o->attr->nbytes = static_cast<off_t>(g_lastSignal.size());
    return _RESMGR_NOREPLY;
}

int closeSignalOcb(resmgr_context_t* ctp, void* reserved, RESMGR_OCB_T* ocb) {
    g_voiceReplies.erase(ocb);
    return iofunc_close_ocb_default(ctp, reserved, reinterpret_cast<iofunc_ocb_t*>(ocb));
}

}  // namespace

int runResmgrFrontend(const a2ui::EndpointContext& ctx, const std::string& signalPath,
                      VerdictLog* log, std::size_t maxTransactions,
                      const std::function<bool()>& beforeDispatch) {
#ifdef A2UI_SECPOL
    if (!proposalPermission.load("propose") || !signalPermission.load("signal")) {
        fprintf(stderr, "a2uid: missing secpol device permissions\n");
        return 1;
    }
#endif
#ifdef A2UI_SECPOL
    a2ui::TransactionSlots<void*, Transaction> transactions(maxTransactions, 4);
#else
    a2ui::TransactionSlots<void*, Transaction> transactions(maxTransactions);
#endif
    g_transactions = &transactions;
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
#ifdef A2UI_SECPOL
    iofunc_attr_init(&attr, S_IFCHR, nullptr, nullptr);
#else
    iofunc_attr_init(&attr, S_IFCHR | 0660, nullptr, nullptr);
#endif
    ioFuncs.read = ioRead;
    ioFuncs.write = ioWrite;
    ioFuncs.close_ocb = closeOcb;

    int id = attachDevice(dpp, "/dev/a2ui", &connectFuncs, &ioFuncs, &attr);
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
#ifdef A2UI_SECPOL
    iofunc_attr_init(&signalAttr, S_IFCHR, nullptr, nullptr);
#else
    iofunc_attr_init(&signalAttr, S_IFCHR | 0600, nullptr, nullptr);
#endif
    signalIoFuncs.read = ioSignalRead;
    signalIoFuncs.write = ioSignalWrite;
    signalIoFuncs.close_ocb = closeSignalOcb;
    int signalId = attachDevice(dpp, signalPath.c_str(), &signalConnectFuncs, &signalIoFuncs,
                                &signalAttr);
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
    if (beforeDispatch && !beforeDispatch()) {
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
