// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Corpus replay: every exported use case builds, projects, and prunes.
// Usage: test_corpus_vectors <use-case-corpus.json>.
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "component.h"
#include "json.h"
#include "message.h"
#include "message_processor.h"
#include "pruner.h"
#include "restriction_policy.h"

using namespace a2ui;

namespace {

Json gCorpus;
const char* kPath = nullptr;

}  // namespace

TEST(corpusFileLoads) {
    CHECK(kPath != nullptr);
    std::ifstream input(kPath);
    CHECK(input.good());
    input >> gCorpus;
    CHECK_EQ(gCorpus["version"].get<std::string>(), "1.0");
    CHECK_EQ(gCorpus["catalogId"].get<std::string>(), "automotive");
    CHECK(gCorpus["cases"].size() >= 1);
}

TEST(everyCaseHasAnIdIntentAndResolvableComponents) {
    for (const Json& entry : gCorpus["cases"]) {
        CHECK(!entry["id"].get<std::string>().empty());
        CHECK(!entry["intent"].get<std::string>().empty());
        for (const Json& name : entry["componentTypes"]) {
            CHECK(fromCatalogName(name.get<std::string>()).has_value());
        }
    }
}

TEST(everyCaseProjectsAndPrunesEndToEnd) {
    for (const Json& entry : gCorpus["cases"]) {
        MessageProcessor processor("automotive", {"v0.9", "1.0"});
        processor.process(Message::createSurface("v0.9", "s", "automotive"));
        std::vector<Json> components;
        Json root = Message::componentEntry("root", "Column");
        Json children = Json::array();
        int index = 0;
        for (const Json& name : entry["componentTypes"]) {
            std::string id = "c" + std::to_string(index++);
            Json comp = Message::componentEntry(id, name.get<std::string>());
            comp["title"] = entry["id"].get<std::string>() + ":" + name.get<std::string>();
            components.push_back(comp);
            children.push_back(id);
        }
        root["children"] = children;
        components.push_back(root);
        processor.process(Message::updateComponents("v0.9", "s", components));

        Component projected = processor.surface("s")->project("root");
        CHECK_EQ(projected.children().size(), entry["componentTypes"].size());

        // Fully restricted: only the glanceable set survives.
        auto pruned = pruneTree(projected, allowedComponents(kFullyRestricted));
        CHECK(pruned.has_value());
        ComponentSet glanceable = failClosedComponents();
        std::function<void(const Component&)> walk = [&](const Component& node) {
            CHECK(glanceable.test(indexOf(node.type())));
            for (const Component& child : node.children()) {
                walk(child);
            }
        };
        walk(*pruned);
    }
}

int main(int argc, char** argv) {
    if (argc > 1) {
        kPath = argv[1];
    }
    return ::a2ui_test::runAll();
}
