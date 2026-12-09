# tests/ — vector replay harness (LANDED, week 1)

Zero-dependency C++ tests (`a2ui_test.h`, ~100 lines — no gtest, so the same
files build on QEMU in week 2): unit contracts per module plus two replay
suites over vendored vectors (12 conformance prune cases, 18 corpus cases).

`export_conformance.py` converts the conformance YAML to JSON at build time
(core/ stays JSON-only). 255 TEST() cases across 27 test binaries (29 ctest
entries including the Python interop and header gates), green on Linux
(GCC 13, `-Wall -Wextra -Werror`), macOS, ASan/UBSan, and QEMU (25 itest
suites). Count verified with `grep -c 'TEST(' tests/test_*.cc`.

TSan aborts inside Qt's `fork`, so `guest_qt_interop` runs on host, ASan,
and the Qt CI job only (`A2UI_QT_INTEROP=OFF` for the TSan job).
