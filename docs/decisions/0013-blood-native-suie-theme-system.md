# 0013 · Flat Blood-red theme system

- Status: accepted
- Date: 2026-12-30

## Context

The initial `ThemeSpec` used generic blue accent colors and flat styles that
ignored Blood `0.0.26`'s native `ui.tokens` palette and `ui.Style` interactive
states. Panels also need to stay visually quiet around video playback without
gradients or drop shadows.

## Decision

- **Flat deep-black and light themes with Blood red.** `controls/themes.blood`
  uses Blood `0.0.26` `ui.tokens` inks (`Text`, `Quiet`, `Accent`, `Danger`)
  over flat neutral grounds:
  - **Dark:** deep black canvas (`#050507`), charcoal-black panels (`#0C0C0F`),
    raised dark controls (`#16161B`), neutral hover (`#202028`), dark red
    active tint (`#2E1115`), neutral hairline borders (`#2E2E36`), silver
    subtle/rail ink (`#8A8F99`), and Blood crimson (`#E8605B`) for primary
    accents, highlights, scrubber fill, and focus borders. Every ink/surface
    pair meets WCAG AA.
  - **Light:** pure white canvas (`#FFFFFF`), off-white panels (`#F7F7F8`),
    light neutral controls (`#EEEEF1`) and hover (`#E7E7EC`), soft red active
    tint (`#FCEAEA`), neutral borders (`#C7C7D0`), slate subtle/rail ink
    (`#63636E`), and Blood crimson (`#C52B30`) for accents, highlights, and
    focus borders. Every ink/surface pair meets WCAG AA.
  - **High Contrast:** pure black (`#000000`) canvas and surfaces, white text
    and 2 pt borders, bright gold (`#FFD666` / `#FFE600`) accent and 3 pt focus
    stroke (WCAG AAA).
- **No gradients or drop shadows.** `ThemeSpec.panel_style` renders flat
  surfaces (`gradient: .None`, `shadow_blur: 0.0`, `shadow_alpha: 0.0`) on
  every panel, menu, empty card, and transport bar across all themes.
- **Native Blood `ui.Style` states and contrast guards.** Buttons, rows, and
  inputs use native `with_hover_bg`, `with_pressed_bg`, `with_hover_border`,
  `with_pressed_border`, `with_focus_for`, and `ui.kit.ButtonSize` metrics.
  Because Blood `0.0.26` fixes its native outer focus ring at 1.5 pt, Bobine
  layers an inner focus border up to 3 pt; `.Accent` buttons use
  `accent_text_rgb` for their inward `pressed_border` so focused primary
  buttons keep AA/AAA contrast against `accent_pressed_rgb`. Slider rails use
  `ThemeSpec.rail_style` (`bg_rgb` trough with a `subtle_rgb` capsule border)
  meeting >= 3:1 non-text contrast in Dark/Light (>= 7:1 in High Contrast), and
  the volume slider always draws a visible thumb even at 0%.
- **Empty-window card only.** `pipeline/player/empty_view.blood` paints a
  decorative three-frame film strip with sprocket perforations and Suie's
  reserved `#D9A653` gold star (`star_rgb`) in the last frame, marked
  `v.decorative()` so it adds no hit targets or accessibility nodes, above
  `Open File` and live shortcut hints. The card disappears as soon as a film
  opens; the picture and letterbox areas remain pure black in every theme.

## Consequences

Every surface stays flat and quiet around video playback, `controls/themes_tests.blood`
and `pipeline/player/theme_view_tests.blood` enforce AA/AAA contrast, rail
visibility, and zero-gradient styling, and playback frames stay free of artwork.
