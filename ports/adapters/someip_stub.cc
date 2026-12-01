// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include <stdio.h>
#include <string.h>

#include <chrono>
#include <cstdint>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <vsomeip/vsomeip.hpp>

// someip_stub: fake vehicle service for bring-up. Offers one service, one
// event, and alternates the motion bit every 2 s so the bridge e2e can
// watch verdicts flip without a car.
//
//   VSOMEIP_CONFIGURATION=stub-vsomeip.json someip_stub
//       --service 0x1234 --instance 0x5678 --eventgroup 1 --event 0x8001
int main(int argc, char** argv) {
    uint16_t service = 0, instance = 0, eventgroup = 0, event = 0;
    for (int i = 1; i < argc; ++i) {
        int value = 0;
        const char* key = argv[i];
        auto take = [&](const char* flag, uint16_t& out) {
            // %i (not %u): stub args arrive as hex (0x1234).
            if (strcmp(key, flag) == 0 && i + 1 < argc &&
                sscanf(argv[i + 1], "%i", &value) == 1 && value >= 0 &&
                value <= 65535) {
                out = static_cast<uint16_t>(value);
                ++i;
                return true;
            }
            return false;
        };
        if (!(take("--service", service) || take("--instance", instance) ||
              take("--eventgroup", eventgroup) || take("--event", event))) {
            fprintf(stderr, "usage: %s --service ID --instance ID --eventgroup ID --event ID\n",
                    argv[0]);
            return 2;
        }
    }
    if (service == 0 || instance == 0 || event == 0) {
        fprintf(stderr, "someip_stub: service/instance/event are required\n");
        return 2;
    }
    std::shared_ptr<vsomeip::application> app =
        vsomeip::runtime::get()->create_application("a2ui-stub");
    if (!app->init()) {
        fprintf(stderr, "someip_stub: vsomeip init failed (VSOMEIP_CONFIGURATION?)\n");
        return 1;
    }
    std::set<vsomeip::eventgroup_t> groups{eventgroup};
    app->register_state_handler(
        [&](vsomeip::state_type_e state) {
            if (state != vsomeip::state_type_e::ST_REGISTERED) {
                return;
            }
            // Order matters: vsomeip requires events before their service.
            app->offer_event(service, instance, event, groups, vsomeip::event_type_e::ET_FIELD);
            app->offer_service(service, instance);
        });
    // Notify from a worker: start() owns the calling thread.
    std::thread worker([&, service, instance, event]() {
        std::this_thread::sleep_for(std::chrono::seconds(3));  // let SD settle
        bool set = false;
        for (;;) {
            set = !set;
            std::shared_ptr<vsomeip::payload> payload =
                vsomeip::runtime::get()->create_payload();
            std::vector<vsomeip::byte_t> bytes{static_cast<vsomeip::byte_t>(set ? 0x01 : 0x00)};
            payload->set_data(bytes);
            app->notify(service, instance, event, payload);
            printf("someip_stub: motion bit %s\n", set ? "SET" : "CLEAR");
            fflush(stdout);
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    });
    worker.detach();
    app->start();
    return 0;
}
