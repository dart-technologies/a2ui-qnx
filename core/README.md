# core/ — portable C++17 policy (LANDED, week 1)

Surface validation, pruner, restriction/action policy, protocol encode.
Zero QNX headers (enforced by the `no_qnx_headers` ctest): the same tests
build on the Linux host and on QEMU.

Port of `a2ui-model` policy + protocol + model (16 files), plus the portable
drive endpoint (`endpoint.h`: surface + snapshot in, projection + verdicts
out) that both QNX seams serve. JSON values are `nlohmann::ordered_json`
(`core/json.h`; insertion-ordered like Java's LinkedHashMap). Known faithful
divergences are marked DIVERGENCE at the site: sorted (not insertion-ordered)
decision maps, and JSON rendering of exotic non-string bindings (unasserted
upstream).

Build: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.
