# Design principles (distilled from QNX Brand Guidelines v2.0, May 2026)

Source: `qnx-brand-guidelines-may-2026.pdf` (74 pp). This file keeps only what
binds our two surfaces — the sizzle video and the A2UI catalog theme — plus
the explicit exclusions (logo, tagline, quadrants: QNX-only assets we do not
touch). Nothing here invents brand language; each rule cites its page.

## The five rules

1. **Coral is the only star.** QNX Coral `#FF443A` appears in every
   communication, used sparingly (p.27). One accent at a time; secondary
   colors only when required (p.35). Nothing else on screen may compete
   with it — no second red, no purple lead, no flooded backgrounds.
2. **Neutral warmth carries the content.** White base, Sand `#F4EBE1` /
   Light Sand `#FBF8F4` to lift and divide, grays only for inactive and
   de-emphasis (pp.29-31). Dark surfaces use web Dark `#181C1E`
   (p.24). Light, refreshing, never heavy.
3. **Onest, three weights max.** Eyebrow and sub-head Medium, headline
   SemiBold, body Regular (p.39). Tracking always 0, leading = size +
   5.8% (p.40). No shadows, outlines, multi-color text blocks, or second
   typeface (p.42). Onest is free (Google Fonts).
4. **Motion means growth, left to right.** Quadrant patterns travel upward,
   outward, bottom-left to top-right — never rotated into decline (p.54).
   Our flows obey the same direction even though we draw no quadrants.
5. **Show the real thing, calmly.** Imagery is natural, authentic,
   realistic; neutral with gentle warmth; calm minimal compositions with
   clear focal points and generous negative space (p.62). No holographic
   overlays, wireframes, or exaggerated digital effects (p.66). Charts
   earn extra pages rather than shrink (p.45).

## Verdict semantics (presentations palette, p.24)

| Meaning | Color | HEX |
|---|---|---|
| ALLOW / gain | Green – Gain | `06CA5F` |
| CONFIRM / caution | Orange | `FFBE5B` |
| REFUSE / loss | Red – Loss | `E4203C` |
| Beat marker / brand moment | QNX Coral | `FF443A` |
| Secondary text on dark | Gray 2 | `8F8F8B` |
| Dark surface | Dark | `181C1E` |

Coral never marks a verdict (it would collide with Red–Loss); it marks the
product itself (a2uid, the CTA, beat openers). For the same reason the
problem-frame solution column is Gain, not Coral: it sits opposite Loss and
must read as fixed at a glance. Purple appears nowhere: the guide reserves
Energizer Purple for critical call-outs (p.32) and we have no call-out that
outranks Coral.

## What we do NOT use (third-party entry)

- The QNX logo, in any variation (toolkit license; pp.12-16).
- The `It all starts here` tagline lockups (QNX communications; pp.17-20).
- Quadrant graphics (only the 8 approved assets may be used, never
  recreated; p.53). We honor their *direction* in our motion instead.
- Photography/AI imagery (official library only; pp.62-63). Our pixels are
  screen recordings and diagrams — real artifacts, which the guide's
  authenticity rule prefers anyway.

## Application map

| Surface | Coral | Type | Base |
|---|---|---|---|
| Sizzle cards/rails/arch | a2uid node, CTA title, `demo:` beat lines | Onest (SemiBold/Medium/Regular) | Dark `#181C1E` |
| A2UI catalog theme | Primary/brand moments (toolbar, order CTA) | Onest headings via `fontVariationSettings` | Existing dark surfaces + QNX tokens |
| Diagrams | Trust-boundary product element only | Monospace stays (code artifact) | Dark |

WCAG spot-checks that matter to us: Coral on Black 6.14 ✓✓, White on
Mahogany 15.15 ✓✓, White on Gray 3 6.58 ✓✓ (p.34). Our dark video cards
(White/Coral on `#181C1E`) sit in the passing band by construction.
