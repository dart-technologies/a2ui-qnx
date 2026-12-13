// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

#include <secpol/secpol.h>

namespace a2ui_qnx {

inline constexpr char kRunType[] = "a2ui_run_t";

class RequestPermission {
public:
    bool load(const char* operation) {
        type_ = secpol_get_type_id(nullptr, kRunType);
        permission_ = secpol_get_permission(nullptr, "a2ui_ipc", operation, SECPOL_PERM_STRICT);
        return type_ != SECPOL_INVALID_TYPE && permission_ != nullptr;
    }

    bool allows(const struct _msg_info& info) const {
        return permission_ != nullptr && secpol_check_permission(&info, type_, permission_) == 0;
    }

private:
    uint32_t type_ = SECPOL_INVALID_TYPE;
    secpol_permission_t* permission_ = nullptr;
};

}  // namespace a2ui_qnx
