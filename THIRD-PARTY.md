# Third-party code in this repo

| Path | Project | License | Version/pin |
|---|---|---|---|
| `third-party/nlohmann/json.hpp` | [nlohmann/json](https://github.com/nlohmann/json) | MIT (header intact) | 3.12.0 (`aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63`, single-include) |
| `vectors/` | aaos-car-libs artifacts | Apache-2.0 | see UPSTREAM.md pin + table |

`third-party/` enters every build as SYSTEM includes, so its warnings never
fail `-Werror`.
