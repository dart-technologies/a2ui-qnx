# Upstream pin

- Upstream: https://github.com/dart-technologies/aaos-car-libs (referenced, not forked)
- Pinned commit: `7dc690265` (`main`, 2026-11-25; moved for the committed
  corpus export — all prior vector hashes re-verified identical)
- Pinned by: seed commit of this repo

## Vendored files

`vectors/` mirrors these upstream paths byte-for-byte at the pinned commit:

| Upstream path | sha256 |
|---|---|
| a2ui-automotive/agent-gateway-v1.schema.json | c3721b7371f6c60c47d2ac6943d3ec393e9f6b5521e1207ad7b27f52f95bcd2f |
| a2ui-automotive/conformance/automotive.yaml | cb731bebe4b8ed310acc17defc013028d2dde1ad3e4849b73b6e1c646cdf0443 |
| a2ui-automotive/demo/nyc-scenarios-v1.json | 6dda7e95add3d1e1f8cf6414533f7077ba260cc257bf81c2233459a5eda69a6f |
| a2ui-automotive/demo/use-case-corpus.json | 62a41345825e15c76cb05f25b5324d35164af0d559b48473f242f2bc63277e5e |
| a2ui-automotive/upstream-schemas/basic-catalog-v1-294dacce.json | d4ce11f8fff2da8d5fd0b2793db524f6aa7eef541eefb6fe2b71f0efc17cbfa9 |
| a2ui-automotive/upstream-schemas/catalog-definition-v1-294dacce.json | 836a48b2deb7ae76c3b68cb4e79c2faa24cba36d4d5396474894796797364d44 |
| a2ui-automotive/upstream-schemas/conformance_schema-legacy-main-44a420b.json | 5af1bce2ac4d29bb0fd72c1486f6cdfa2cd2bae4ed91f73e285d2e97128a0bda |
| a2ui-automotive/upstream-schemas/conformance_schema-v1-294dacce.json | 35f485950bfb77b3e8705d006a136eae08860be8013c7381d044aa49d274c3e8 |

## Re-vendoring

```bash
# from an aaos-car-libs checkout at the new pin:
for f in $(sed -n '/| a2ui-/{s/^| //; s/ |.*//p}' UPSTREAM.md); do
  mkdir -p vectors/$(dirname $f) && cp $AAOS/$f vectors/$f
done
# then update the pin line and the table above
```

A re-vendor updates the pin line and this table as one reviewed unit.
