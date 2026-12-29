# Controllers

The Options' Controller Layout screen's pictures (port/src/options/controller_layout.cpp): a front view of each family of pad the button
symbols name (`input.glyph_device`), in the game's parchment with a navy outline, each button a socket its symbol is drawn in.
`controllers.json` says which picture each symbols' style shows and where each button is on it (its centre, from 0 to 1 across and down).
Drawn by `tools/controllers/build_controllers.py`, which writes this folder: the PS3 pad and the Steam Controller on SirFancyBacon's
controller template (`tools/controllers/controller_template.svg`), their buttons put in it; the DualSense, the Xbox pad, the Switch 2
Pro controller and the Steam Deck drawn from a few points each, their proportions measured from PadCrafter's diagrams as a reference
(nothing of those drawings is used, and no maker's mark is drawn). `line.png` is the white the screen draws its lines with.

| File | What | Author | Licence |
|---|---|---|---|
| `playstation.png` | A DualSense (the PS4's and PS5's symbols) | Noktus Nimbus, generated | CC0 1.0 (public domain dedication) |
| `ps3.png` | A PlayStation pad without one (the PS3's) | SirFancyBacon's template, generated | CC0 1.0 |
| `xbox.png` | An Xbox pad | Noktus Nimbus, generated | CC0 1.0 |
| `switch.png` | A Switch 2 Pro controller | Noktus Nimbus, generated | CC0 1.0 |
| `steamdeck.png` | A Steam Deck | Noktus Nimbus, generated | CC0 1.0 |
| `steamcontroller.png` | A Steam Controller | SirFancyBacon's template, generated | CC0 1.0 |
| `line.png` | A white square the lines are drawn with | Noktus Nimbus | CC0 1.0 |
