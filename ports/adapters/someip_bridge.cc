// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "someip_map.h"

#include <stdio.h>
#include <string.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <vsomeip/vsomeip.hpp>

#include "bridge_util.h"

// someip_bridge: vsomeip bring-up adapter. Subscribes to the service events
// in the rule file (see someip_map.h) and posts registry updates on CHANGE
// only, plus a periodic refresh (--refresh-ms, default 5 s) so a daemon
// restart recovers without waiting for the next bus change. Bring-up
// scaffold: programs replace the rule table with their service catalog;
// the subscribe/eval/post loop stays.
//
//   VSOMEIP_CONFIGURATION=bridge-vsomeip.json someip_bridge
//       --rules rules.json --signal-dev /tmp/sig.sock [--refresh-ms N]
namespace {

// Bound on one intake post: a wedged intake stalls a bus callback for at
// most this long (posts normally ack in well under a millisecond).
constexpr int kPostTimeoutMs = 100;

std::vector<a2ui::ports::SomeipRule> g_rules;
std::string g_signalPath;
// Locking: g_postMutex serializes every intake post (only one thread ever
// blocks in postReading); DisplayPostState carries its own brief inner
// lock. Order is always postMutex-outer, state-inner — never the reverse,
// so no deadlock. g_subscribed rides g_postMutex (subscribe bursts are
// fast and never nest with posting).
a2ui::ports::DisplayPostState g_posts;
std::mutex g_postMutex;
std::set<std::tuple<uint16_t, uint16_t, uint16_t, uint16_t>> g_subscribed;  // g_postMutex

void usage(const char* prog) {
    fprintf(stderr,
            "usage: VSOMEIP_CONFIGURATION=<json> %s --rules PATH --signal-dev PATH "
            "[--refresh-ms N]\n"
            "  --rules PATH: rule-table JSON (see ports/adapters/someip_map.h)\n"
            "  --signal-dev PATH: signal intake socket\n"
            "  --refresh-ms N: re-post live readings every N ms (default 5000, 0 disables)\n",
            prog);
}

void postDelivered(const std::string& display, int mask, uint64_t epoch) {
    std::lock_guard<std::mutex> post(g_postMutex);
    if (g_posts.epoch(display) != epoch) {
        return;  // service went down after the claim: stay disconnected
    }
    if (a2ui::ports::postReading(g_signalPath, display, mask, "delivered", kPostTimeoutMs) !=
        "ok\n") {
        fprintf(stderr, "someip_bridge: intake nacked %s mask %d\n", display.c_str(), mask);
        return;
    }
    g_posts.commit(display, epoch, mask);
}

void onEvent(const std::shared_ptr<vsomeip::message>& message) {
    auto payload = message->get_payload();
    if (!payload) {
        return;
    }
    std::string display;
    int mask = 0;
    if (!a2ui::ports::evalSomeipEvent(g_rules, message->get_service(), message->get_instance(),
                                      message->get_method(), payload->get_data(),
                                      static_cast<int>(payload->get_length()), display,
                                      mask)) {
        return;  // no rule matched: not our signal
    }
    a2ui::ports::DisplayPostState::Claim claim = g_posts.claim(display, mask);
    if (!claim.changed) {
        return;  // unchanged: suppress the post
    }
    postDelivered(display, mask, claim.epoch);
}

// Runs on the availability callback (any thread): a dead service must not
// leave a stale delivered reading behind. Holds the post mutex across the
// whole sequence so no in-flight event or refresh tick can post (or commit)
// a delivered reading after the disconnect.
void onServiceDown(uint16_t service, uint16_t instance) {
    std::lock_guard<std::mutex> post(g_postMutex);
    for (const auto& rule : g_rules) {
        if (rule.service != service || rule.instance != instance) {
            continue;
        }
        // Bump the epoch (stale claims die at re-check) and forget the mask
        // (the re-offered value must post even if it equals the old one:
        // the registry now holds disconnected, not that mask).
        g_posts.markDown(rule.display);
        // Mask value is advisory on disconnect (resolve fails closed
        // regardless); 0x1ff states the assumption explicitly.
        if (a2ui::ports::postReading(g_signalPath, rule.display, 0x1ff, "disconnected",
                                     kPostTimeoutMs) != "ok\n") {
            fprintf(stderr, "someip_bridge: intake nacked %s disconnect\n",
                    rule.display.c_str());
        }
    }
    // Forget subscriptions: a re-offer re-subscribes cleanly.
    for (auto it = g_subscribed.begin(); it != g_subscribed.end();) {
        if (std::get<0>(*it) == service && std::get<1>(*it) == instance) {
            it = g_subscribed.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string rulesPath, signalPath;
    int refreshMs = 5000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--rules") == 0 && i + 1 < argc) {
            rulesPath = argv[++i];
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
        } else if (strcmp(argv[i], "--refresh-ms") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long value = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || value < 0 || value > 3600000) {
                fprintf(stderr, "someip_bridge: --refresh-ms must be 0-3600000\n");
                return 2;
            }
            refreshMs = static_cast<int>(value);
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (rulesPath.empty() || signalPath.empty()) {
        usage(argv[0]);
        return 2;
    }
    {
        FILE* file = fopen(rulesPath.c_str(), "rb");
        if (!file) {
            fprintf(stderr, "someip_bridge: cannot read %s\n", rulesPath.c_str());
            return 1;
        }
        std::string text;
        char chunk[4096];
        size_t count = 0;
        while ((count = fread(chunk, 1, sizeof(chunk), file)) > 0) {
            text.append(chunk, count);
        }
        fclose(file);
        if (!a2ui::ports::parseSomeipRules(text, g_rules)) {
            fprintf(stderr, "someip_bridge: malformed rules in %s\n", rulesPath.c_str());
            return 1;
        }
    }
    g_signalPath = signalPath;
    std::shared_ptr<vsomeip::application> app =
        vsomeip::runtime::get()->create_application("a2ui-bridge");
    if (!app->init()) {
        fprintf(stderr, "someip_bridge: vsomeip init failed (VSOMEIP_CONFIGURATION?)\n");
        return 1;
    }
    // Canonical vsomeip order (see hello_world_client): handlers before
    // start(), request on registration, subscribe on availability. A
    // subscribe issued before the offer is lost, so availability (re)drives
    // it, deduped across flaps.
    auto subscribeRules = [&app](uint16_t service, uint16_t instance) {
        std::lock_guard<std::mutex> lock(g_postMutex);
        for (const auto& rule : g_rules) {
            if (rule.service != service || rule.instance != instance) {
                continue;
            }
            auto key = std::make_tuple(rule.service, rule.instance, rule.eventgroup,
                                       rule.event);
            if (g_subscribed.insert(key).second) {
                // NB: 4th arg is the major version (ANY), 5th the event.
                app->subscribe(rule.service, rule.instance, rule.eventgroup,
                               vsomeip::ANY_MAJOR, rule.event);
            }
        }
    };
    std::set<std::pair<uint16_t, uint16_t>> requested;
    for (const auto& rule : g_rules) {
        if (requested.insert({rule.service, rule.instance}).second) {
            app->register_availability_handler(
                rule.service, rule.instance,
                [subscribeRules](uint16_t service, uint16_t instance, bool available) {
                    if (available) {
                        subscribeRules(service, instance);
                    } else {
                        onServiceDown(service, instance);
                    }
                });
        }
        app->register_message_handler(rule.service, rule.instance, rule.event, onEvent);
    }
    if (refreshMs > 0) {
        std::thread([refreshMs]() {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(refreshMs));
                // postDelivered re-checks each entry's epoch: a service that
                // went down after the snapshot neither posts nor commits.
                for (const auto& entry : g_posts.snapshot()) {
                    postDelivered(entry.display, entry.mask, entry.epoch);
                }
            }
        }).detach();
    }
    app->register_state_handler([&app, &requested](vsomeip::state_type_e state) {
        if (state != vsomeip::state_type_e::ST_REGISTERED) {
            return;
        }
        for (const auto& service : requested) {
            app->request_service(service.first, service.second);
        }
        printf("someip_bridge: watching %zu rules\n", g_rules.size());
        fflush(stdout);
    });
    app->start();
    return 0;
}
