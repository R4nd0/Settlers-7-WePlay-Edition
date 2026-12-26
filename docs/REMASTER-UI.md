# Remaster interface: filled sides on ultrawide screens

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Part of Subtle and Full, and a choice of its own without them.

Subproject U1, waves 4 and 5. Off by default. The game's full-screen pictures have a
fixed width and leave the sides of an ultrawide screen open: the boards show the bright
world there, the loading pictures black bars. The feature continues the tech board's wall
with its own mirrored, darkening edge, and lays every map and painting on a blurred, dark
copy of itself. Nothing is stretched. At 16:9 and narrower it does nothing.

## How the game draws its interface (measured 2026-12-24)

Recorded draws at 1920x1080, 2560x1440 and 2560x1080; 4K only by replaying them.

- The layout is always 1200 units high, its width follows the screen: 2133 at
  16:9, 2844 at 2560x1080. HUD, menus and panels are placed from the corners or
  the middle and are correct on ultrawide.
- Text is rendered from the fonts at the output size: one texel for each pixel
  at 1080p and 1440p. There is nothing to sharpen.
- Icons and frames are drawn for 1200 lines, have no mipmaps and are stretched
  with a bilinear filter: 1.2 times at 1440p, 1.8 times at 4K. The archive has no
  larger set.
- Every interface draw uses one program pair and one vertex of 28 bytes.

**Not built.** A sharper cubic filter for the icons raises edge contrast by 12 to
13 %, but the difference can hardly be seen at normal size, not even at 4K: a
no-go by the project's visibility rule. It would also need protection against
neighbours in the shared textures. Sharper fonts and new HUD places are not needed.

The places come from the game's interface scripts, in units of the screen's height:

| Picture | Texture | Width x height | Open sides |
| --- | --- | --- | --- |
| Tech board | `gui_techboard` | 2.000 x 1 | wider than 2:1 |
| Credits | `gui_techboard` | 2.100 x 1.05 | wider than 2.1:1 |
| Loading a map or a save | `gui_trade_map_large` | 1.645 x 1 | always; filled when wider than 16:9 |
| Trade board | `gui_trade_map_large` | 2.500 x 1.52, dragged up and down | wider than 2.5:1, so 32:9 but not 21:9 |
| Trade board, small template | `gui_trade_map` | 1.707 x 1 | always; filled when wider than 16:9 |
| Loading a campaign map | `Campaign01/map01` to `map12` | 2.000 x 1 | wider than 2:1 |
| Loading without a map's name | `ui2` | 2.000 x 1 | wider than 2:1 |
| Loading the main menu | `splash` | 2.000 x 1, centre at 56.2 % of the width | wider than 1.78:1 |

The loading map leaves 72 px on each side at 1920x1080 too. That is the original look and
stays. Menu pages are panels over the 3D scene or cover the whole width: nothing to fill.

**Sharper full-screen pictures: not built.** At 1440p they are enlarged 1.4 times (trade board
1.8), at 4K 2.1 and 2.6 times. A cubic filter with sharpening, compared at 4K size on the two
boards, gives slightly harder lines and shows the compression blocks as well.

## How it works

`native/remaster_ui.h` (layout and drawing), `native/on12_spatial_hook_ui.h` (switch).

A picture counts only if all of this fits; otherwise the frame stays the game's own:
1. the game's interface vertex program, original or with the shipped rotation
   correction, by SHA-256;
2. the texture: 2048x1024 DXT1 and the content of its whole first level (64-bit
   value), one of the 17 above. The answer is kept on the texture object, so a reused address is no risk;
3. the quad in the game's vertex buffer: this texture's slot, the whole texture,
   plain image program, not rotated;
4. its place: size, middle and height of a row above, and a side that is open. A board
   without open sides, as the trade board at 21:9, stays the game's own;
5. a screen wider than 16:9 by more than 2 % (1366x768 is a 16:9 screen).

The game's draw is never changed. The fill is one additional draw before it with
the program the game has bound; texture, sampler, scissor test and vertex buffer
are bound again afterwards. No shader, no file and no derived picture is shipped;
the 128x64 copy is computed in memory when a picture is first seen; only the last one is kept.

The sides of the boards and the credits lie under the whole interface, because the game draws
the minimap before the board. They are therefore drawn at the first interface draw of a frame when the
last frame had the board: it appears one frame after the board and goes one
frame after it.

## Switch and counters

`on12-ui.private.command` in the host folder: four 32-bit values 16, 1, sequence,
1 or 0. Report: `ui_sequence`, `ui_enabled`, `ui_active`, `ui_boards`,
`ui_loadings` (filled frames), `ui_textures` (recognised), `ui_declined`
(texture known, quad or place not), `ui_failed`, `ui_frame_us` (mean time on the
game thread for each frame) and `ui_worst_us`. To go back: value 0, or leave the file out.

## Checks

    python tools/remaster/test_ui.py
    python tools/remaster/lease.py run --holder U1 -- python tools/remaster/ui_fixture.py --archive <Gfx.bba> --runtime <payload> --output work/ui/fixture-01

Without the lease: add `--card "Radeon(TM) Graphics"` (the processor's graphics).

The fixture draws every picture at each of its places, the twelve campaign pictures too, on the product's
D3D9On12: sides covered and the picture unchanged at 2560x1080, 3440x1440, 3840x1080 and 2560x720; state restored; one changed byte
in the texture, a closed board and a trade board without open sides leave the game's picture;
byte-identical at 1920x1080, 2560x1440, 1920x1200 and 1280x1024.

**In the game, wave 6** (2560x720 and 2560x1080, 2026-12-25). Credits, the campaign loading pictures (maps 7 and 3) and, at
2560x1080, `ui2` (placed by a test script) filled, off and on in one start,
nothing stretched, none failed or declined. A start before showed the campaign picture of map 3 with black sides half a second after
it appeared: textures that were looked at once were forgotten only after 64 frames, which lasts for seconds on a loading screen. Now
half a second is enough. That this was the cause is inferred from the code and the next start, not proven.

**In the game, wave 5** (test copy, save 69, one start for each size, 2026-12-24).
- 32:9 (2560x720): loading map, trade board (also dragged), tech board and the main menu's
  painting filled; switched off and on in the same start; HUD, minimap, candles and lamp stay on top.
  254 board and 634 loading frames filled, none failed or declined.
- 21:9 (2560x1080): the same, but the trade board covers the screen and is declined, as intended.
- Game thread: about 20 microseconds a frame with a board open. The first time a painting is seen
  costs 1.1 to 2.1 ms once.

**In the game, wave 4** (the same copy and save, one start for each size).
- 2560x1080: loading map and tech board filled, switched off and on again in the
  same start; minimap, candles, player list and HUD stay on top. 335 loading and
  355 board frames filled, none failed; the trade board was declined, as intended.
- 1920x1080: both textures recognised, no frame filled.
- Time on the game thread: 15 to 23 microseconds for each frame. Once for each
  start 1.6 ms on the loading screen (recognise the picture and compute the copy)
  and 0.33 ms when the board is opened for the first time.
- The strips beside the board still pass input to the world: there the topmost
  widget is the game view, as before. Input handling is not touched, so a click on
  the wall can select something behind it.

Captures of the running game are not a byte proof for 16:9, because candles and
HUD move between two captures. The fixture is.

## Goods over carriers in generated frames

The game places these small pictures every frame at the figure they belong to, but draws them with the interface. A generated
frame moves the world and leaves the interface where it was, so goods trembled against the ground while the camera moved.
`native/remaster_marks.h` finds them by their place in the first interface batch (after the world picture and the clock:
25 units high, not rotated, with the number that follows) and `WorldMarks` draws them a second time into the picture without
interface, so the generator moves them with the world. The scan ends at the first quad it does not know: the rest of the
interface is never touched. Report: `mark_draws`, `mark_failures`.

Observed 2026-12-26 at 1600x900 with a moving camera: before, the picture stood still in every second frame and then moved by two
pixels; now it moves in each. Left as in the original: over a walking figure it steps with the simulation, about 3 pixels ten times a second.

## Minimap beyond 3276 pixels

The engine stores rotation centres in tenths of a pixel with 16 bits. Recorded
minimap lines moved to a width of 3440 (calculated, no game run): 59 of 132 rotated
parts get a wrong centre with the original program, none with the correction of
`native/ui_rotation_engine.h`.

## Open

- 3440x1440, 3840x1080 and 4K were drawn in the fixture, not in a game run.
- Not seen in the game: the small trade board. A test script put its picture into another template; it then lay at the left
  and was declined, which says nothing about the real template. Its place comes from the scripts and was drawn in the fixture. The other campaign pictures share one place with the two seen. If a place is wrong,
  the picture stays the game's own.
- Cutscenes and videos were not looked at on ultrawide.
- Only the German archive of the test copy was checked. Another picture content in
  another edition would leave the original.
