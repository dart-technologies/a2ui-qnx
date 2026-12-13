// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Resource-manager seams: the drive contract as /dev/a2ui, plus the trusted
// vehicle-signal intake as /dev/a2ui_signals (0600, root-only). /dev/a2ui:
// each open is one transaction (write the surface request JSON, read the
// reply back with offset/length semantics). /dev/a2ui_signals: each write is
// one complete signal update ({"display","mask","source",...}); reads echo
// the last accepted update. Shell drive use keeps one fd open for both:
//
//   exec 3<>/dev/a2ui && echo "$REQ" >&3 && cat <&3 && exec 3<&-

#include <cstddef>
#include <functional>
#include <string>

#include "endpoint.h"
#include "verdict_log.h"

namespace a2ui_qnx {

// Runs the resmgr dispatch loop for both devices. Appends one audit line
// per drive transaction when log is non-null (compute time only: partial
// re-reads of one reply log once). Returns only on fatal error.
int runResmgrFrontend(const a2ui::EndpointContext& ctx, const std::string& signalPath,
                      VerdictLog* log, std::size_t maxTransactions,
                      const std::function<bool()>& beforeDispatch = {});

}  // namespace a2ui_qnx
