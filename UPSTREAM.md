# Upstream pin

- Upstream: https://github.com/dart-technologies/aaos-car-libs (referenced, not forked)
- Pinned commit: `8c6b4c2336d2c7235ecec9d59706f8419c899b6b` (`main`, 2026-11-25; moved for upstream PR #84,
  route-preview dismissal Confirm → OK — only nyc-scenarios-v1.json differs)
- Pinned by: seed commit of this repo

## Vendored files

`vectors/` mirrors these upstream paths byte-for-byte at the pinned commit:

| Upstream path | sha256 |
|---|---|
| a2ui-automotive/agent-gateway-v1.schema.json | c3721b7371f6c60c47d2ac6943d3ec393e9f6b5521e1207ad7b27f52f95bcd2f |
| a2ui-automotive/conformance/automotive.yaml | cb731bebe4b8ed310acc17defc013028d2dde1ad3e4849b73b6e1c646cdf0443 |
| a2ui-automotive/demo/nyc-scenarios-v1.json | 4e438eca59fe7d78d7473d5a295bd1989e2b65e0cac6593e85db0ce556a05727 |
| a2ui-automotive/demo/use-case-corpus.json | 62a41345825e15c76cb05f25b5324d35164af0d559b48473f242f2bc63277e5e |
| a2ui-automotive/upstream-schemas/basic-catalog-v1-294dacce.json | d4ce11f8fff2da8d5fd0b2793db524f6aa7eef541eefb6fe2b71f0efc17cbfa9 |
| a2ui-automotive/upstream-schemas/catalog-definition-v1-294dacce.json | 836a48b2deb7ae76c3b68cb4e79c2faa24cba36d4d5396474894796797364d44 |
| a2ui-automotive/upstream-schemas/conformance_schema-legacy-main-44a420b.json | 5af1bce2ac4d29bb0fd72c1486f6cdfa2cd2bae4ed91f73e285d2e97128a0bda |
| a2ui-automotive/upstream-schemas/conformance_schema-v1-294dacce.json | 35f485950bfb77b3e8705d006a136eae08860be8013c7381d044aa49d274c3e8 |

## Re-vendoring

```bash
python3 scripts/revendor-upstream.py check   # verify hashes
python3 scripts/revendor-upstream.py sync --aaos $AAOS --pin <sha>  # re-vendor
```

A re-vendor updates the pin line and this table as one reviewed unit.
