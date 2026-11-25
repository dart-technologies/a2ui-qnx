// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Resource-manager seam: the same drive contract as /dev/a2ui. Each open is
// one transaction: write the request JSON, then read the reply JSON back with
// regular offset/length semantics. Shell use keeps one fd open for both:
//
//   exec 3<>/dev/a2ui && echo "$REQ" >&3 && cat <&3 && exec 3<&-

namespace a2ui_qnx {

// Runs the resmgr dispatch loop. Returns only on fatal error.
int runResmgrFrontend();

}  // namespace a2ui_qnx
