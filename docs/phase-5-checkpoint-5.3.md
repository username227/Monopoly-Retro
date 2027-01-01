# Checkpoint 5.3 — Board rendering and player presentation

The 5.2 manual acceptance was completed by the maintainer. This checkpoint
implements the board and player presentation in the consolidated Phase 5 plan.

- Full-width rectangular perimeter, with GO at bottom right and all 40
  positions resolved through the engine board definition, not space IDs.
- Black/grey unowned properties, player-color backgrounds with white text
  when owned and grey text when mortgaged. The group stripe persists;
  green house indicators and red hotel indicators reflect actual development.
- Six distinguishable colored token shapes with contrasting outlines;
  multiple occupants remain visible. Jail and Just Visiting are separate.
- The interior contains players/cash/holdings/current-player net worth,
  dice/actions/scrollable event log, and scrollable selected-space information.
  The property panel includes title-deed amounts, actual ordinary rent,
  rent schedule, owner, mortgage and construction details.
- Clicking or keyboard-selecting a square inspects it without dispatching
  a game decision. Selecting a player opens an interior portfolio dialog.
  The engine remains the authority for all state and financial calculations.
- The shared application visibility policy conceals the choosing player's
  calculated net worth during a pending historical fixed-vs-percentage
  income-tax decision, including in the portfolio; cash and assets remain
  visible. Later statistics views must use the same policy.
- Dice and log entries derive from gameplay events, rather than predicted
  rolls. The presentation log retains the latest 512 entries.

The existing bitmap ASCII font remains in use; narrow layouts can wrap or
shrink longer names. The engine's current US board is used; alternative
board setup belongs to 5.4. No original DOS graphics or other game assets
were imported. Full card and trade presentation are scheduled for 5.5 and
5.7, respectively. Double-click action confirmation is deferred to 5.5
alongside the gameplay controller.

## Verification

The extended GUI smoke test checks responsive perimeter geometry, distinct
nonsequential board IDs, six-player layouts, jail/visiting occupancy,
mortgages and developments, property/portfolio selection without changing
game state, and tax visibility/restoration. The application regression
checks concealment of only the player making the historical tax choice.
Local Linux Release strict-warning compilation and SDL dummy-video smoke
were used, including populated board rendering at multiple canvas sizes.

The desktop acceptance covers the ownership colors and group stripes,
house/hotel markers, overlapping tokens, jail separation, resizing and
fullscreen, dice and event log behavior, and read-only property and portfolio
navigation. Dummy-driver coverage does not substitute for physical desktop
legibility and interaction checks.

## Desktop-feedback correction

The dice are centered as a pair, approximately doubled in size on the
widescreen layout (adaptively smaller on compact layouts), with the move
counter below. Tokens use illuminated upper-left faces, dark right/lower
bevels and contrast outlines, preserving seat shapes and colors; the maximum
token size is slightly larger, with multiple occupants still fitting.

The movement pacing portion of 5.9 was brought forward in response to
desktop feedback. Actual forward distance is returned by the engine for
ordinary dice and speed-die movement. The application renders each traversed
square using a read-only token override while preventing further decisions;
the engine itself commits the move atomically exactly once. The display
shows Go To Jail before the jail transfer, not a fabricated perimeter route
to Jail. Direct relocations and non-dice effects without movement metadata
still update instantly; richer card/express follow-up animation remains
5.9. The per-square delays are Instant / 80 / 200 / 350 / 500 ms, in speed
order, plus the existing ordinary action pacing. Space can dismiss the
presentation without executing another decision, pause/menu/dialog freeze
the animation, and switching animations off or selecting Very Fast dismisses
an active path. Auction pacing is unchanged. No engine RNG, rule behavior,
or save format changed.

Regression tests cover exact per-square dwell and clockwise wraparound,
all five speeds, disabled/skipped movement, the Go To Jail transfer, and
a full 40-square roll. The GUI smoke covers paused movement, read-only
animation, and final placement.
