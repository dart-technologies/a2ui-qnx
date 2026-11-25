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

#include <map>
#include <string>

#include "endpoint.h"

namespace a2ui_qnx {
namespace {

// One transaction per open: the request accumulates across writes; the first
// read computes the reply once and serves it with offset semantics. Keyed by
// OCB pointer in a side table (no custom OCB); the dispatch loop below is
// single-threaded, so no locking is needed.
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

int ioRead(resmgr_context_t* ctp, io_read_t* msg, RESMGR_OCB_T* ocb) {
    auto* o = reinterpret_cast<iofunc_ocb_t*>(ocb);
    Transaction& txn = transactions()[ocb];
    if (!txn.computed) {
        txn.reply = a2ui::driveTransaction(txn.request);
        txn.computed = true;
        // A fresh reply always reads from zero: the writes that built the
        // request advanced the offset past its end.
        reinterpret_cast<iofunc_ocb_t*>(ocb)->offset = 0;
    }
    int ignored = 0;
    if (iofunc_read_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    int nbytes = msg->i.nbytes;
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
    int wireBytes = msg->i.nbytes;
    int ignored = 0;
    if (iofunc_write_verify(ctp, msg, o, &ignored) != EOK) {
        return errno;
    }
    int nbytes = wireBytes;
    Transaction& txn = transactions()[ocb];
    if (txn.request.size() + static_cast<std::size_t>(nbytes) > kMaxRequestBytes) {
        return EFBIG;
    }
    std::string chunk(static_cast<std::size_t>(nbytes), '\0');
    if (resmgr_msgread(ctp, chunk.data(), nbytes, sizeof(msg->i)) == -1) {
        return errno;
    }
    txn.request.append(chunk);
    txn.computed = false;
    txn.reply.clear();
    o->offset += nbytes;
    // The status carries the byte count for _IO_WRITE.
    MsgReply(ctp->rcvid, nbytes, nullptr, 0);
    return _RESMGR_NOREPLY;
}

int closeOcb(resmgr_context_t* ctp, void* reserved, RESMGR_OCB_T* ocb) {
    transactions().erase(ocb);
    return iofunc_close_ocb_default(ctp, reserved, reinterpret_cast<iofunc_ocb_t*>(ocb));
}

}  // namespace

int runResmgrFrontend() {
    dispatch_t* dpp = dispatch_create();
    if (dpp == nullptr) {
        fprintf(stderr, "a2uid: dispatch_create failed: %s\n", strerror(errno));
        return 1;
    }

    resmgr_connect_funcs_t connectFuncs;
    resmgr_io_funcs_t ioFuncs;
    iofunc_attr_t attr;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connectFuncs, _RESMGR_IO_NFUNCS, &ioFuncs);
    iofunc_attr_init(&attr, S_IFCHR | 0666, nullptr, nullptr);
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
    fflush(stdout);

    dispatch_context_t* ctp = dispatch_context_alloc(dpp);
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
