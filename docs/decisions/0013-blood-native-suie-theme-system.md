# 0013 · Blood-native Suie theme system

- Status: accepted
- Date: 2026-12-30

## Context

The initial `ThemeSpec` used generic blue accent colors and flat styles that
ignored Blood `0.0.26`'s native `ui.tokens` palette, `ui.Style` interactive
states, and Bobine's Suie cinema palette in `PROJECT.md`.

## Decision

- **Blood tokens fused with Suie's cinema palette.** `controls/themes.blood`
  builds Dark and Light directly from `ui.tokens.Theme` (`tone(.Base/.Raised/.Overlay/.Sunken)`
  and `ink(.Text/.Quiet/.Accent/.Warn/.Danger)`) paired with Suie's booth tones:
  - **Dark:** soot canvas (`#101016`), Blood base/raised panels, bruised-violet
    card ground (`#291C30`), oxblood active tint (`#361722`), moonlit pewter
    subtle ink (`#85889A`), Blood crimson primary accent (`#E8605B`), and Blood
    warn gold UI highlight (`#E0AE57`). Suie's canonical `#D9A653` lives in
    `star_rgb` and is reserved exclusively for the star in `empty_view.blood`.
    Every ink/surface pair meets WCAG AA.
  - **Light:** Blood sunken/base/raised grounds (`#FFFFFF` canvas), Blood
    crimson primary (`#C52B30`), Blood warn antique gold (`#7E4F04`), and
    adjusted light hover/card grounds so every ink meets WCAG AA.
  - **High Contrast:** pure black (`#000000`) canvas/surfaces, white text and
    2 pt borders, bright gold (`#FFD666` / `#FFE600`) accent and 3 pt focus
    stroke, flat styling with shadows and gradients disabled (WCAG AAA).
- **Native Blood `ui.Style` states and contrast guards.** Buttons, rows, and
  inputs use native `with_hover_bg`, `with_pressed_bg`, `with_hover_border`,
  `with_pressed_border`, `with_focus_for`, shadows, and `ui.kit.ButtonSize`
  metrics. Because Blood `0.0.26` fixes its native outer focus ring at 1.5 pt,
  Bobine layers an inner focus border up to 3 pt; `.Accent` buttons use
  `accent_text_rgb` for their inward `pressed_border` so focused primary
  buttons keep AA/AAA contrast against `accent_pressed_rgb`. Slider rails use
  `ThemeSpec.rail_style` (`bg_rgb` trough with a `subtle_rgb` capsule border)
  meeting >= 3:1 non-text contrast in Dark/Light (>= 7:1 in High Contrast), and
  the volume slider always draws a visible thumb even at 0%. `panel_gradient`
  takes effective `ui.MotionPref` and flattens gradients for High Contrast or
  any non-`Full` motion preference.
- **Empty-window cinema card only.** `pipeline/player/empty_view.blood` paints
  a decorative three-frame film strip with sprocket perforations and Suie's
  `#D9A653` star in the last frame, marked `v.decorative()` so it adds no hit
  targets or accessibility nodes, above `Open File` and live shortcut hints.
  The card disappears as soon as a film opens; the picture and letterbox areas
  remain pure black in every theme.

## Consequences

All three themes stay tied to Blood's native token system, `controls/themes_tests.blood`
enforces AA/AAA contrast on text, accent focus borders, star ink, and slider
rails, and the video frame stays free of UI artwork during playback.
