# app_rb_hud

Drawing on the panel's HUD layer (`rb_overlay.h`, owned by app_rb_display):
rounded rectangles, circles and text in Inter SemiBold, baked at five sizes by
`tools/make_font.py` into `rb_font_data.h` (8-bit coverage per glyph; ASCII
plus a few marks: · ’ — ° …).

- **Contract:** one task draws into `rb_overlay_back()`, then
  `rb_overlay_swap()`; drawing composes over what the layer holds.
- **Text:** `rb_text()` aligns in a box, wraps at spaces, ends a cut line with
  an ellipsis.
- **Dependencies:** app_rb_display (the layer).
- **Font:** Inter, SIL Open Font License 1.1 (`fonts/OFL.txt`).
