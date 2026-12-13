# Third-party code in this repo

| Path | Project | License | Version/pin |
|---|---|---|---|
| `third-party/nlohmann/json.hpp` | [nlohmann/json](https://github.com/nlohmann/json) | MIT (header intact) | 3.12.0 (`aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63`, single-include) |
| `third-party/monocypher/` | [Monocypher](https://github.com/LoupVaillant/Monocypher) | CC0-1.0 OR BSD-2-Clause (`LICENCE.md` intact) | 4.0.2 (tarball `38d07179738c0c90677dba3ceb7a7b8496bcfea758ba1a53e803fed30ae0879c`; `monocypher.c` `afe2b098c8569577a84488e0b98d276d1fba6506adea68bb9241a52111734c59`; `monocypher.h` `f78bb31255cfb7beba66afd2137f5194c8a025cf40488b6cc1e295234d43f374`) |
| `vectors/` | aaos-car-libs artifacts | Apache-2.0 | see UPSTREAM.md pin + table |

`third-party/` enters every build as SYSTEM includes, so its warnings never
fail `-Werror`.
