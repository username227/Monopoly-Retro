# Checkpoint 5.2 — Retro interface toolkit, display and menus

The SDL3 graphical target now uses an independent immediate-mode toolkit
with rectangular buttons, dialogs, checkbox controls, selectable scrolling
lists, dropdown choices, numeric input, progress indicators, scrollable text,
keyboard focus and contextual help. No engine rules or game save data changed.
The existing CLI and simulator are unchanged. The consolidated Phase 5 plan
supplied by the maintainer is retained in `phase-5-plan.md`.

## Display and menu behavior

- Black background, restrained colors, sharp rectangular borders, monospaced
  bitmap text through a single font rendering method.
- Adaptive logical canvas for widescreen and 4:3, using high-DPI renderer
  output size and logical-coordinate mouse conversion. Minimum window
  1024 x 768; adjustable interface size 75–125%. Fullscreen via F11 or Options.
- Normal window geometry, fullscreen, scale, menu-bar visibility, speed,
  animation and sound preferences and keyboard mappings are stored separately
  from game saves using SDL's per-user preference directory (interface.cfg).
  Off-screen saved positions are ignored. Compositors that do not expose
  window positions can leave placement to the desktop. Invalid preferences
  fall back to bounded or default values; replacement uses a temporary file.
- Alt reveals/focuses the menu; the pointer at the top edge reveals it.
  Options > Display can pin it. Left/right and up/down navigate an open
  menu, Enter selects; Escape or clicking outside closes it. Tab and
  Shift+Tab navigate focus in dialogs; repeated key events do not activate
  controls. Shortcut editing supports one key or modifier combination,
  detects conflicting/reserved focus-navigation bindings, and restores defaults.
- Game, Rules, Players, Property, Statistics, Options and Help menus are
  present. Operations assigned to later checkpoints explicitly identify
  their checkpoint rather than pretending to execute. Game > New demo
  restarts the diagnostic game (full setup in 5.4); Continue dismisses the
  menu; Quit exits. Ctrl+N, F1, F11, Pause, Space, Escape and Alt act now.
  Save/load shortcuts show the 5.13 notice; F1–F5 no longer tune speed
  (use Options > Pacing). Sound/animation options are stored now; actual
  effects are 5.9.
- The diagnostic game remains usable with the action list, Confirm, Advance,
  and Pause buttons. While menus or dialogs are open, AI progression is
  suspended; the full safe-boundary pause/timer rules remain 5.5/5.10.
  Trade details remain 5.7. The board, portfolios, full rules, game log,
  profiles and statistics remain assigned to their planned checkpoints.

The toolkit currently uses SDL's bundled ASCII bitmap text. It supplies a
working crisp monospaced backend without a new dependency or third-party game
assets. Full Unicode glyph support will require a replacement font backend
before accepting arbitrary player names.

## Verification

The extended existing `gui.smoke` test runs under SDL's dummy video driver.
It checks engine dispatch and rendering of each implemented dialog, then
synthetic mouse/keyboard input, repeated-key suppression, direct numeric
input, dropdown selection, list scrolling, focus traversal, adaptive canvas,
configuration save/replace/restore, conflicting shortcut rejection, keyboard
menu navigation, remapped shortcut routing and pause/resume.

Local Linux Release: CMake/Ninja build with strict warnings, SDL 3.4.0 from
an existing local source tree configured for dummy-video testing. The pinned
CI and system-SDL packaging paths remain unchanged. Actual Linux desktop /
Windows window placement, fullscreen, scaling legibility and pointer interaction
require manual graphical testing; dummy-driver tests do not certify them.

Manual acceptance:
1. Launch the game, expose menus with Alt and mouse, navigate and dismiss them.
2. Open Options > Display, pin/unpin menu, change interface size, toggle
   fullscreen and resize to 4:3 and widescreen.
3. Change speed, sound/animation preferences and shortcuts; close and relaunch
   to verify settings. Restore default shortcuts.
4. Play diagnostic turns with keyboard and mouse. Confirm deferred menu items
   describe the later checkpoint, and no transaction is executed accidentally.
