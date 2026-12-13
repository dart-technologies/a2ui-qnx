// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the JSONL verdict log: line shape for drive/invoke/
// error transactions, unparseable inputs, and real file appends.
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "a2ui_test.h"
#include "endpoint.h"
#include "verdict_log.h"

using namespace a2ui;

namespace {

// Production-shaped post timestamps (see test_endpoint.cc): synthetic small
// times would read as expired under the default staleness.
int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

EndpointContext demoCtx() {
    EndpointContext ctx;
    ctx.allowClientSnapshot = true;
    return ctx;
}

Json driveRequest() {
    Json wire = Json::object();
    wire["surfaceId"] = "s";
    wire["version"] = "1.0";
    wire["catalogId"] = "automotive";
    Json store = Json::object();
    store["id"] = "store";
    store["component"] = "Button";
    store["action"] = "purchase";
    Json root = Json::object();
    root["id"] = "root";
    root["component"] = "Column";
    root["children"] = Json::array({"store"});
    wire["components"] = Json::array({store, root});
    wire["root"] = "root";
    Json snapshot = Json::object();
    snapshot["mask"] = 0;
    snapshot["trustworthy"] = true;
    wire["snapshot"] = snapshot;
    return wire;
}

// Flat files, not mkdtemp dirs: the live verdict log already proves
// /tmp writes work on every target, while mkdtemp proved fussy on QNX.
std::string uniquePath(const char* tag) {
    return "/tmp/a2ui-vlog-" + std::to_string(static_cast<int>(getpid())) + "-" + tag +
           ".jsonl";
}

std::string readWhole(const std::string& path) {
    std::ifstream file(path);
    std::ostringstream out;
    out << file.rdbuf();
    return out.str();
}

bool exists(const std::string& path) {
    std::ifstream file(path);
    return file.good();
}

int lineCount(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    int count = 0;
    while (std::getline(file, line)) {
        ++count;
    }
    return count;
}

std::string invokeRequest(int n) {
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "act" + std::to_string(n);
    wire["display"] = "driver";
    return wire.dump();
}

void appendInvoke(a2ui_qnx::VerdictLog& log, int n) {
    std::string request = invokeRequest(n);
    log.append(request, driveTransaction(request, demoCtx()));
}

}  // namespace

TEST(driveLineCarriesVerdictsAndProvenance) {
    std::string request = driveRequest().dump();
    std::string reply = driveTransaction(request, demoCtx());
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "drive");
    CHECK_EQ(line["surface"].get<std::string>(), "s");
    CHECK_EQ(line["mask"].get<int>(), 0);
    CHECK_EQ(line["source"].get<std::string>(), "demo");
    CHECK_EQ(line["decisions"]["store"].get<std::string>(), "CONFIRM");
}

TEST(invokeLineCarriesDecision) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    EndpointContext ctx;
    ctx.signals = &signals;
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "purchase";
    wire["display"] = "driver";
    std::string request = wire.dump();
    std::string reply = driveTransaction(request, ctx);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "invoke");
    CHECK_EQ(line["action"].get<std::string>(), "purchase");
    CHECK_EQ(line["decision"].get<std::string>(), "CONFIRM");
}

TEST(admitLineCarriesVerdict) {
    AdmissionKey key{};
    key.fill(0x07);
    ProjectionRegistry registry(key);
    EndpointContext ctx;
    ctx.registry = &registry;
    Json wire = Json::object();
    wire["op"] = "admit";
    wire["token"] = Json::object({{"v", 2},
                                  {"id", "4242"},
                                  {"tag", std::string(64, '0')}});
    wire["projection"] = "{}";
    std::string request = wire.dump();
    std::string reply = driveTransaction(request, ctx);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "admit");
    CHECK_EQ(line["admit"].get<std::string>(), "unsigned-projection");
}

TEST(executeLineCarriesVerdict) {
    AdmissionKey key{};
    key.fill(0x07);
    ProjectionRegistry registry(key);
    EndpointContext ctx;
    ctx.registry = &registry;
    Json wire = Json::object();
    wire["op"] = "execute";
    wire["display"] = "driver";
    wire["action"] = "purchase";
    wire["actionToken"] = Json::object({{"v", 2},
                                        {"id", "4242"},
                                        {"nonce", std::string(32, '0')},
                                        {"tag", std::string(64, '0')}});
    std::string request = wire.dump();
    std::string reply = driveTransaction(request, ctx);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "execute");
    CHECK_EQ(line["execute"].get<std::string>(), "unsigned-action");
}

TEST(errorLineCarriesCategory) {
    std::string reply = driveTransaction("{not json}", demoCtx());
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{not json}", reply));
    CHECK_EQ(line["error"].get<std::string>(), "malformed");
}

TEST(unparseableRequestLogsDegradedLine) {
    // Garbage request, valid reply: the line degrades (unknown fields) rather
    // than hiding a reply we did produce.
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("\xff\xfe", "{}"));
    CHECK_EQ(line["op"].get<std::string>(), "drive");
    CHECK_EQ(line["display"].get<std::string>(), "?");
    CHECK_EQ(line["mask"].get<int>(), -1);
}

TEST(largeValidReplyLogsFully) {
    // Replies legitimately run to 256 KiB: the verdict line must carry the
    // enforced values, not degrade to "unparseable". Many small nodes (not
    // one huge string) so the reply stays inside the reply budgets.
    Json reply = Json::object();
    reply["display"] = "driver";
    reply["mask"] = 0;
    // Nested groups (not one flat object) to stay inside maxKeysPerObject.
    Json decisions = Json::object();
    for (int g = 0; g < 20; ++g) {
        Json group = Json::object();
        for (int i = 0; i < 200; ++i) {
            group["action" + std::to_string(g * 200 + i)] = "ALLOW";
        }
        decisions["group" + std::to_string(g)] = group;
    }
    reply["decisions"] = decisions;
    std::string text = reply.dump();
    CHECK(text.size() > 64 * 1024);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{}", text));
    CHECK_EQ(line["display"].get<std::string>(), "driver");
    CHECK_EQ(line["mask"].get<int>(), 0);
    CHECK(line.contains("decisions"));
}

TEST(flatLargeDecisionsLogFully) {
    // A flat decisions object past the 256-key request budget still logs
    // (the reply budget covers the projection cap): no "unparseable".
    Json reply = Json::object();
    reply["display"] = "driver";
    reply["mask"] = 511;
    Json decisions = Json::object();
    for (int i = 0; i < 300; ++i) {
        decisions["action" + std::to_string(i)] = "REFUSE";
    }
    reply["decisions"] = decisions;
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{}", reply.dump()));
    CHECK_EQ(line["display"].get<std::string>(), "driver");
    CHECK_EQ(line["mask"].get<int>(), 511);
    CHECK(line.contains("decisions"));
    CHECK_EQ(line["decisions"].size(), static_cast<std::size_t>(300));
}

TEST(rotationShiftsBackupsAndDropsOldest) {
    // maxBytes == one line: every append after the first rotates. Six
    // lines into keep=3 leaves exactly the newest three, newest live.
    std::string path = uniquePath("rot");
    std::string first = invokeRequest(0);
    int64_t oneLine =
        static_cast<int64_t>(a2ui_qnx::VerdictLog::formatLine(first, driveTransaction(first, demoCtx()))
                                 .size());
    {
        a2ui_qnx::VerdictLog log(path, oneLine, 3);
        for (int i = 0; i < 6; ++i) {
            appendInvoke(log, i);
        }
    }
    CHECK_EQ(lineCount(path), 1);
    CHECK_EQ(lineCount(path + ".1"), 1);
    CHECK_EQ(lineCount(path + ".2"), 1);
    CHECK(!exists(path + ".3"));
    CHECK(readWhole(path).find("\"act5\"") != std::string::npos);
    CHECK(readWhole(path + ".1").find("\"act4\"") != std::string::npos);
    CHECK(readWhole(path + ".2").find("\"act3\"") != std::string::npos);
    std::remove(path.c_str());
    std::remove((path + ".1").c_str());
    std::remove((path + ".2").c_str());
}

TEST(keepOneRestartsLiveFile) {
    std::string path = uniquePath("keep1");
    std::string first = invokeRequest(0);
    int64_t oneLine =
        static_cast<int64_t>(a2ui_qnx::VerdictLog::formatLine(first, driveTransaction(first, demoCtx()))
                                 .size());
    {
        a2ui_qnx::VerdictLog log(path, oneLine, 1);
        for (int i = 0; i < 3; ++i) {
            appendInvoke(log, i);
        }
    }
    CHECK_EQ(lineCount(path), 1);
    CHECK(readWhole(path).find("\"act2\"") != std::string::npos);
    CHECK(!exists(path + ".1"));
    std::remove(path.c_str());
}

TEST(unboundedWhenMaxBytesZero) {
    std::string path = uniquePath("unbounded");
    {
        a2ui_qnx::VerdictLog log(path, 0, 3);
        for (int i = 0; i < 5; ++i) {
            appendInvoke(log, i);
        }
    }
    CHECK_EQ(lineCount(path), 5);
    CHECK(!exists(path + ".1"));
    std::remove(path.c_str());
}

TEST(existingSizeSeedsTheCap) {
    // Reopening a log that already crossed the cap rotates on the first
    // append (the pre-existing content moves to path.1 intact).
    std::string path = uniquePath("seed");
    std::string first = invokeRequest(0);
    int64_t oneLine =
        static_cast<int64_t>(a2ui_qnx::VerdictLog::formatLine(first, driveTransaction(first, demoCtx()))
                                 .size());
    {
        std::ofstream prefill(path);
        for (int i = 0; i < 3; ++i) {
            prefill << "{\"seed\":" << i << "}\n";
        }
    }
    {
        a2ui_qnx::VerdictLog log(path, oneLine, 2);
        appendInvoke(log, 7);
    }
    CHECK_EQ(lineCount(path), 1);
    CHECK_EQ(lineCount(path + ".1"), 3);
    CHECK(readWhole(path).find("\"act7\"") != std::string::npos);
    std::remove(path.c_str());
    std::remove((path + ".1").c_str());
}

TEST(badKeepThrows) {
    bool threw = false;
    try {
        a2ui_qnx::VerdictLog log(uniquePath("badkeep"), 1024, 0);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(rotationFailureDoesNotGrowLiveLog) {
    std::string path = uniquePath("rotationfailure");
    const std::string first = invokeRequest(0);
    const auto oneLine = a2ui_qnx::VerdictLog::formatLine(first, driveTransaction(first, demoCtx()));
    CHECK_EQ(mkdir((path + ".1").c_str(), 0700), 0);
    {
        a2ui_qnx::VerdictLog log(path, static_cast<int64_t>(oneLine.size()), 2);
        appendInvoke(log, 0);
        appendInvoke(log, 1);
        CHECK_EQ(log.dropped(), 1ULL);
    }
    CHECK_EQ(lineCount(path), 1);
    CHECK(readWhole(path).find("\"act0\"") != std::string::npos);
    std::remove(path.c_str());
    rmdir((path + ".1").c_str());
}

TEST(asyncAuditRedactsGuestIdentifiersAndDrains) {
    std::string path = uniquePath("async");
    {
        a2ui_qnx::VerdictLog log(path, 8192, 1, 4);
        std::string request = driveRequest().dump();
        log.append(request, driveTransaction(request, demoCtx()));
        appendInvoke(log, 0);
    }
    const auto written = readWhole(path);
    CHECK_EQ(lineCount(path), 2);
    CHECK(written.find("\"decisionCounts\"") != std::string::npos);
    CHECK(written.find("\"store\"") == std::string::npos);
    CHECK(written.find("\"surface\"") == std::string::npos);
    CHECK(written.find("\"display\"") == std::string::npos);
    CHECK(written.find("\"act0\"") == std::string::npos);
    std::remove(path.c_str());
}

TEST(asyncSaturationAndIoFaultsDoNotPreventReplies) {
    const auto path = uniquePath("async-faults");
    std::promise<void> writing, resume, syncing, resumeSync, recovered;
    auto started = writing.get_future();
    auto gate = resume.get_future();
    auto syncStarted = syncing.get_future();
    auto syncGate = resumeSync.get_future();
    auto recoveredWrite = recovered.get_future();
    int writes = 0;
    int syncs = 0;
    uint64_t dropsWhileBlocked = 0;
    uint64_t totalDrops = 0;
    bool repliesProduced = false;
    bool completedWhileBlocked = false;
    {
        a2ui_qnx::VerdictLog log(path, 8192, 1, 1, {
            [&](int fd, const void* bytes, std::size_t size) -> ssize_t {
                if (++writes == 1) {
                    writing.set_value();
                    gate.wait();
                    errno = EIO;
                    return -1;
                }
                if (writes == 3) {
                    recovered.set_value();
                }
                return write(fd, bytes, size);
            },
            [&](int fd) {
                if (++syncs == 1) {
                    syncing.set_value();
                    syncGate.wait();
                    errno = EIO;
                    return -1;
                }
                return fsync(fd);
            },
        });
        appendInvoke(log, 0);
        const bool writerBlocked = started.wait_for(std::chrono::seconds(2)) ==
                                   std::future_status::ready;
        auto requests = std::async(std::launch::async, [&] {
            if (writerBlocked) {
                const auto request = driveRequest().dump();
                const auto reply = driveTransaction(request, demoCtx());
                log.append(request, reply);
                const auto next = driveTransaction(request, demoCtx());
                log.append(request, next);
                repliesProduced =
                    reply.find("\"projection\"") != std::string::npos && reply == next;
                dropsWhileBlocked = log.dropped();
            }
        });
        completedWhileBlocked = requests.wait_for(std::chrono::seconds(2)) ==
                                std::future_status::ready;
        resume.set_value();
        requests.get();
        if (syncStarted.wait_for(std::chrono::seconds(2)) == std::future_status::ready) {
            appendInvoke(log, 3);
        }
        resumeSync.set_value();
        if (recoveredWrite.wait_for(std::chrono::seconds(2)) == std::future_status::ready) {
            totalDrops = log.dropped();
        }
    }
    CHECK(completedWhileBlocked);
    CHECK(repliesProduced);
    CHECK_EQ(dropsWhileBlocked, 1ULL);
    CHECK_EQ(totalDrops, 3ULL);
    CHECK_EQ(writes, 3);
    CHECK_EQ(syncs, 2);
    CHECK_EQ(lineCount(path), 2);
    std::remove(path.c_str());
}

TEST(appendsToRealFile) {
    char path[] = "/tmp/a2ui-verdict-test-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd != -1);
    close(fd);
    {
        a2ui_qnx::VerdictLog log(path);
        std::string request = driveRequest().dump();
        log.append(request, driveTransaction(request, demoCtx()));
        log.append("{bad", driveTransaction("{bad", demoCtx()));
    }
    std::ifstream file(path);
    std::string first, second;
    std::getline(file, first);
    std::getline(file, second);
    CHECK(Json::parse(first).contains("decisions"));
    CHECK_EQ(Json::parse(second)["error"].get<std::string>(), "malformed");
    std::remove(path);
}

A2UI_TEST_MAIN()
