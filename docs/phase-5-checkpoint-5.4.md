# Checkpoint 5.4 — New Game configuration and rule presets

The initial 5.3 board presentation and subsequent dice/token/movement
corrections passed the maintainer's desktop review. The consolidated roadmap
now records the contextual Y/N purchase and similar decisions (5.5), numeric
and strategic AI auction bidding (5.8), and short dice-roll animation (5.9).

## Setup and configuration

The desktop launches a centralized New Game overlay, with the existing
perimeter visible wherever the canvas allows. Game > New Game (or the
configured shortcut) reopens setup without disturbing a running game until
Start Game succeeds. Cancel resumes the existing game; cancelling initial
startup exits. The layout follows the saved centralized table mockup, with
the current independent retro toolkit, not imported game artwork.

- USA and UK boards, 2–6 players, editable names, human or AI control,
  independent AI personality/difficulty, color and token selections. The
  existing engine's Random, Easy, Normal, Hard and Stupid profiles are
  offered, with names independent of identity and difficulty. Human AI
  fields are disabled; choosing an occupied color or token swaps assignments
  so every seat remains visually identifiable.
- Seven dialogs cover every stable engine RuleId, with separate deck edition
  and shuffle entries. Fields are typed, with whole-number parsing and
  engine validation. Optional numeric settings accept "default" or "none".
  Zero limits retain their existing engine semantics. Timed mode initializes
  a positive default duration; other modes reset the timer. Scalar rules are
  validated before category OK, and full board/player funding/deck validation
  before Start Game. Cheating is disclosed and rejected for multiple humans;
  the existing Advanced Game Controls authorization covers signed luck, with
  per-player live advanced edits remaining later work.
- Category OK applies only the category; Cancel discards its draft. Restore
  Defaults restores only factory values for that category. Save as Default
  merges only its category into persisted local defaults, while the current
  draft is applied with OK. Save All as Default persists all current rules.
- Local defaults, factory defaults, seven existing built-in rule presets,
  and named presets are separate. Named presets support save, load, rename,
  delete, and importing an existing native rule-configuration file, including
  valid custom decks. All native rule files use the existing checked engine
  serialization. The setup does not provide an individual custom-card authoring
  tool. A preset affects rules, not lineup. The last successfully started
  lineup (including board and appearance) is saved independently.
- The Rules menu can inspect current authoritative game rules. Opening New
  Game rules or presets edits a new-game draft, not live rules.
- Setup and saved defaults use the SDL per-user preference directory, with
  invalid settings rejected or restored to safe defaults. Native game save
  formats are unchanged; graphical appearance will need to be included in the
  GUI saved-session metadata at 5.13.

## UK profile

The conventional London property names, board-position IDs, shared classic
price/rent schedule, regional tax defaults and GBP presentation are now an
engine board profile. The existing US card definitions/text are unchanged.
UK built-in cards localize the current action tables' destination labels and
currency, rather than claiming to reproduce separate historical UK card
editions. Custom deck imports retain their own descriptions. The existing
ASCII bitmap font renders GBP rather than a pound glyph and player/preset
editing is currently printable ASCII. The original DOS archive is not used.

## Verification

GUI smoke exercises all stable rule IDs, six-player UK setup, independent
names/difficulty, selected appearance, invalid funding and multiple-human
cheating, category-default isolation, cancellation, lineup roundtrip and
replacement, named preset save/rename/delete, built-in selection, native
custom-deck import, successful Start Game and read-only cancellation over an
existing game. It renders the new layout at multiple canvas dimensions.
Application regression coverage checks regional board data, localized card
destinations and save roundtrip. The previous board, movement and toolkit
regressions are retained.

Desktop acceptance: start a USA and UK game with different lineups; verify
selected colors/tokens and AI fields, cycle all categories, edit and cancel
a value, restore one category, save category/all defaults and relaunch.
Inspect built-in and named presets. Verify invalid rules cannot start a game
and cancelling New Game does not replace the current session. Dummy-driver
checks cannot certify actual monitor legibility, OS text input or window
interactions.

## Desktop text-editing correction

The shared single-line editor now handles insertion at the caret, repeated
Backspace/Delete, mouse drag and double-click selection, Shift navigation,
Home/End, Ctrl+A/C/X/V and replacement of selected text. Long values scroll
horizontally with the caret. Selection resets on focus or external value
changes; text input is enabled only while an editable field has focus.
Player names, rule values, preset names and import paths share the editor;
the display-scale numeric control uses it too, retaining explicit Enter
to apply and +/- or up/down to adjust. Printable ASCII and existing field
length limits remain unchanged. Repeated gameplay/button shortcuts are
still suppressed. GUI smoke exercises the key routing and editor events,
including copy/cut/paste, field isolation, scrolling and length limits.
