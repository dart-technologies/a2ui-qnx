// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "bridge_util.h"

#include "json.h"
#include "signal_post.h"

namespace a2ui {
namespace ports {

std::string postReading(const std::string& socketPath, const std::string& display, int mask,
                        const std::string& source, int timeoutMs) {
    Json update = Json::object();
    update["display"] = display;
    update["mask"] = mask;
    update["source"] = source;
    return postSignalUpdate(socketPath, update.dump(), timeoutMs);
}

}  // namespace ports
}  // namespace a2ui
