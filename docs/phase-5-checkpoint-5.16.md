# Checkpoint 5.16 — Final visual refinement

This implementation preserves the approved light information center, dark
perimeter, ownership colors, group bands, house/hotel graphics, and upright
player tokens. No game rules, timing or save formats change.

- Jail and Just Visiting use a vertical divider, with independent labels and
  token packing. The jail area has a small original cell-door illustration.
- Special squares have independently drawn pixel illustrations: direction
  arrow, car, cell door, Chance compass/star, treasure chest, train,
  electricity, water and tax notice. Railroad/utility illustrations occupy
  their existing color bands; other symbols have reserved space away from
  player tokens. Traditional labels remain visible and authoritative.
- Chance is orange and Community Chest is yellow; each has a dedicated
  illustration area and separate scrollable card text. The same space/explicit
  acknowledgement rules and Fast Mode behavior remain intact.
- The existing 5.15 application icon, launcher, maximized window preference
  and help-reference refinements are included in this branch.

Automated smoke coverage checks board geometry, separate jail token regions,
card layout, actual drawn deck colors, both boards with 2–6 players, varied
UI scales, crowded developed properties, and rendering without state mutation.
The existing functional and engine suite is retained.

Manual maintainer acceptance is still required: check the new artwork and
vertical jail labels in actual gameplay on USA and UK boards; examine crowded
spaces, built properties, both card types and long card text, minimum-size
windows, fullscreen and dialog readability. Adjust the visual proportions if
necessary before the comprehensive 5.17 acceptance gate.

## Visual review adjustments

Corner artwork now takes a larger, explicitly reserved area above the label,
while the original 29-unit token strip remains untouched. Jail artwork grows
only within space left after reserving room for the label and tokens. Railroad
and utility art uses one shared size bounded by the narrower of the two band
orientations, instead of sizing each icon independently. Card surfaces, art
regions, text areas and acknowledgment controls now use coordinated orange or
yellow palettes with dark text and contrasting borders. Added layout and
rendered-color regression checks; manual visual review remains required.

Following desktop review, all property color bands grow by up to 25 percent,
including street, railroad and utility bands. Horizontal growth is bounded at
the minimum window size to retain the existing price and token regions and
at least 12 logical units for the name. The common-size railroad and utility
illustrations therefore grow together rather than shrinking the side icons to
the earlier horizontal size. Buildings use the same expanded band regions.

Just Visiting has its own original two-seated-visitors illustration, mirroring
the cell-door art and reserving an independent upright token region below it.
The geometry checks cover both illustrations and all six token slots.

### AI trade cadence refinement
An AI may initiate at most one new trade per full turn, across the between-turn,
pre-roll, extra-roll (doubles), end-turn and debt-resolution windows. This is a
deterministic limit on initiation, not a replacement for strategic valuation or
rejection memory. Accepting, rejecting or withdrawing an offer consumes the
attempt; responses and counteroffers in an existing negotiation remain legal.
A new turn resets the limit. Native save format 18 persists the initiators;
older saves retain the most recent plausible attempt from their existing
trade-window history, which cannot reconstruct every earlier attempt.

### Pre-beta reliability and card typography
- Numeric overflow now pauses gameplay, explains the error and permits recovery saves rather than exiting the GUI. The existing checked monetary arithmetic and transactional engine state are preserved.
- Optional diagnostic capture is bounded to 4,096 records (including an explicit truncation notice) and 1,024 bytes per message; existing oversized diagnostic streams are normalized on load. Audit records remain independent and unchanged. Export cursors remain stable; diagnostics do not grow indefinitely.
- History publication retries after a transient failure, with a five-second backoff and explicit retry when the history browser is opened. Competitive elapsed time is captured only once.
- Current statistics defer animated GO salary and landing bonuses, including cash and displayed net worth, until the same arrival frame used by the main board.
- Preferences and lineups use exclusive same-volume staging and atomic replacement. Profile read-modify-write operations also use OS-held locks, preventing simultaneous instances from allocating duplicate IDs or losing independent changes. A conflicting operation reports failure instead of corrupting the file.
- Chance and Community Chest retain their colors, imagery and Space acknowledgment. Text is centered on both axes with size chosen to fit; exceptionally long custom text retains centered scrollable wrapping.
