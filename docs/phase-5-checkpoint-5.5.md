# Checkpoint 5.5 — Gameplay controller and turn progression

Based on accepted 5.4 including the shared text-editor corrections. The SDL
shell opts into the interactive turn-flow policy; headless/manual application
controller clients retain their existing single-command behavior. No original
DOS assets or source archive are used.

## Turn flow

- Space rolls for order/movement or ends a resolved turn; it never answers
  a purchase, trade, tax-choice, card-choice, auction or Speed Die decision.
  Mandatory owned-property rent, non-deed landings, card draws, fixed taxes
  and affordable mandatory debts resolve after presentation automatically.
  A legal deliberate rent-evasion alternative remains explicit until 5.10.
- A resolved ordinary human turn requires only roll and End turn (two
  deliberate presses if animation is allowed to finish). Doubles stay with
  the same player. The between-turn window is closed automatically for the
  upcoming human, after any queued eligible transaction is accommodated;
  the AI uses its existing decision policy at its own boundaries. If both
  timing rules are before-roll, the engine already advances after resolution;
  a host-only acknowledgement prevents the next player from rolling before
  the human finishes their turn. Space during animation may skip presentation
  but never doubles as a second decision.
- The purchase panel uses property name, list price/currency and explicit
  Yes (Y)/No (N). Unavailable purchases disable Yes. No uses engine decline
  (auction or no auction depending on rules). Keyboard and mouse activate the
  same checked action. Trade responses, stalemate and pay-or-draw card choices
  likewise use contextual Y/N; other exceptional choices use a selection
  list, with double-click confirmation, and a separate OK button. The
  historical income-tax choice shows flat amount and rate but not the
  computed confidential worth. Only actual draws are recorded in the log,
  with card descriptions; the complete trading/auction presentation is later.
- Held gameplay keys do not repeat, while 5.4 text navigation still repeats.

## Transaction and pause boundaries

The GUI had already opted into the engine's transaction windows; this
checkpoint explicitly consumes them. Engine read-only window queries respect
independent construction/trade timing, jail restrictions, active seats,
and current-player/mortgage restrictions. They are not substitutes for
individual engine previews and commands. Requests for construction, mortgages
or trading can be made via the central controls or Property menu; an
ineligible request queues (and can be cancelled) until a legal human seat
at a presentation-complete safe boundary. A held window blocks ordinary
turn progression and host clock updates, including AI progression. Closing
resumes without an additional decision. Pending landings, debts, auction
bids, and other atomic phases cannot be used by these discretionary windows.
The existing debt and auction action sets remain available for their
mandatory decisions.

The basic construction/mortgage window lists legal operations, selected
human seat, cash and quoted costs/refunds. The initial trade initiator
supports a single deed and/or cash each way, validates the engine preview,
then explicitly sends it. Complex mortgage/development transfers are
deferred to the full 5.7 editor rather than silently accepting adjustments.
Full dedicated modes, letter-based rapid construction and mortgage
controls, multi-asset trade editor, counteroffers, and expanded
negotiation details remain 5.6/5.7. The application controller already
accepts the complete native TradeTerms/TradePreview for future editors.

Explicit Pause requested during a pending/animated transaction is queued
until a safe boundary; it may be cancelled while queued. On a safe boundary
it stops the host clock and decision dispatch until Resume. This is an
interactive host pause, not a change to stored engine timer state. The later
5.10 cheating-specific UI/timing and 5.13 save metadata are not implemented
here. Existing menus and read-only dialogs keep their prior modal behavior.

## Validation

Application regressions verify two-press ordinary rent for all three timing
modes, explicit purchase/decline with auctions enabled and disabled, historical
tax and Speed Die selection, actual drawn card metadata, pay-or-draw choice,
doubles, queued safe pause and construction interruption, mortgage legality,
independent trade scheduling, stale trade preview rejection, and protected
auction bids. SDL smoke checks keyboard and mouse equivalence, ignored held
Y/N and Space, purchase/decline, automatic closing of a human's between-turn
window and double-click confirmation. Existing 5.4 text editing, board,
movement and configuration regressions remain.

Desktop acceptance: ordinary roll/end turn, Y/N with both auction rule
settings, double-click exceptional actions, actual card descriptions,
queued finance requests during AI moves and cancellation, legal financial
operations, Pause/Resume during and after movement. The future visual polish
and dice-roll animation remain 5.9; flexible bidding remains 5.8.

## Desktop acceptance corrections

The maintainer confirmed Y/N purchases, two-press ordinary turns and basic
trade details. The deck edition editor was stuck on Latest when Custom
was unavailable. Each selector now excludes unavailable Custom choices
before cycling. Loaded custom decks are kept independently in the setup
draft (not in a built-in engine deck); they can be reselected after cycling
through built-in editions or reopening the category. Loading another preset,
reopening New Game, or restoring factory card defaults resets the applicable
cached definitions. The active built-in deck remains valid and contains no
custom definitions.

The GUI now consumes the actual card event's description for both human and
AI drawers, appends it to the game log, and retains it in the current
presentation until the next dice roll. Empty draws and card-chain limits are
reported honestly. No new card definitions or changes to card wording are
introduced. SDL smoke verifies forward and backward cycling for both decks,
custom reselection without leaking definitions between decks, and actual
Chance and Community Chest log entries for humans and AI without duplicates.

The roadmap explicitly places legal mortgage financing during pending
property purchase and shaded three-dimensional houses/hotels in 5.6.
Dedicated graphical Chance/Community Chest cards with mandatory manual
Space/Continue acknowledgement, no reading time limit, and no held-key
repetition are reserved for 5.9.

The approved light-center visual correction uses white backgrounds in the
Players, Turn and Property areas, light grey information panels and controls,
black primary text, muted dark grey secondary text, dark teal headings and
amber focus outlines. Perimeter colors, ownership fills, menus and other
in-game dialogs retain the dark palette. SDL smoke checks actual rendered pixels for the
light/dark separation and that the palette does not leak into dialogs.


The New Game screen and all its rule/preset pages now use the same light
palette, retaining the dark surrounding board. Escape exits fullscreen
before any dialog cancellation or shortcut routing, preserves the current
draft or active game, and ignores key repeat. Windowed cancellation and the
configurable fullscreen toggle remain unchanged. SDL smoke checks the setup
and rule/preset palette, and exercises the F11/Escape transition without
discarding the New Game configuration.


Board tokens now use taller upright silhouettes, with a small shaded foot,
contrasting outlines, and adaptive packing for up to six occupants on one
square. The reserved strip on horizontal cells is enlarged while labels,
prices and building indicators remain separate; side and jail regions
also use the upright packing. The lineup preview and player badges mirror
the standing pieces. SDL smoke checks token proportions, bounds and
non-overlap at the supported test geometries.

The Escape priority described above was superseded in checkpoint 5.9: active menus or dialogs are cancelled before exiting fullscreen.
