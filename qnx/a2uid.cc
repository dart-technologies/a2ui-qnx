// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.

// a2uid: the QNX policy service. One engine (core/), two native doors: the
// channel server on the main thread and the /dev/a2ui resmgr frontend on a
// worker thread.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>

#include "channel_server.h"
#include "resmgr_frontend.h"

namespace {

void* resmgrThread(void*) {
    return reinterpret_cast<void*>(static_cast<intptr_t>(a2ui_qnx::runResmgrFrontend()));
}

}  // namespace

int main() {
    pthread_t resmgr;
    if (pthread_create(&resmgr, nullptr, resmgrThread, nullptr) != 0) {
        perror("a2uid: pthread_create(resmgr)");
        return 1;
    }
    pthread_detach(resmgr);
    return a2ui_qnx::runChannelServer();
}
