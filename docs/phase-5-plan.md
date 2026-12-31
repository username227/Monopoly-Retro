# **Phase 5 — Retro Graphical Interface and Playable Game**

Phase 5 will transform the existing C++20 game engine into a complete, independently designed graphical game, preserving the speed, simplicity and keyboard-oriented gameplay of classic DOS games while providing modern configurability.

This phase also includes the engine extensions identified during our graphical interface discussions. These are explicit development requirements, not deferred enhancements.

## **1. Fundamental design principles**

- Fast, responsive, keyboard-oriented gameplay.
- All ordinary gameplay functions accessible without navigating menus.
- Full mouse support alongside keyboard controls.
- Original DOS-inspired graphical presentation, including menus and dialogs.
- No unnecessary confirmations, mandatory animations or artificial delays.
- Complete separation of game rules, AI decision-making and graphical presentation.
- Preservation of existing engine functionality, corrected card wording and regression tests.
- Linux and Windows support from the beginning.
- No background music.
- All existing game options exposed through the graphical interface.

SDL3 is the selected graphical framework, with a custom retro interface toolkit.

## **2. Development checkpoints**

| Checkpoint | Scope                                                       |
| ---------- | ----------------------------------------------------------- |
| 5.1        | SDL3 application foundation and architecture                |
| 5.2        | Retro interface toolkit, display and menus                  |
| 5.3        | Board rendering and player presentation                     |
| 5.4        | New Game configuration and rule presets                     |
| 5.5        | Gameplay controller and turn progression                    |
| 5.6        | Construction, mortgages and property management             |
| 5.7        | Trading and AI negotiation interface                        |
| 5.8        | Auctions, debt resolution and bankruptcy                    |
| 5.9        | Animation, sound and gameplay pacing                        |
| 5.10       | Cheating engine integration and detection                   |
| 5.11       | Player profiles, names and controller substitution          |
| 5.12       | Victory and post-victory solo gameplay                      |
| 5.12.1     | In-game rule configuration                                   |
| 5.13       | Save management and application persistence                 |
| 5.14       | Current and historical statistics                           |
| 5.15       | Functional integration audit and missing control implementation |
| 5.16       | Final visual implementation and refinement                    |
| 5.17       | Comprehensive regression, manual acceptance and beta readiness |

The checkpoint numbering and sequencing are proposed here based on our agreed requirements. The functionality itself reflects our discussions.

## **5.1 — SDL3 application foundation and architecture**

Establish the graphical application without coupling the engine to SDL3.

- Separate graphical application target.
- SDL3 dependency integration for Linux and Windows.
- Application controller connecting engine decisions to graphical controls.
- Engine event consumption and presentation sequencing.
- Independent application preferences and game state.
- Nonblocking event loop.
- Automated build and regression testing.
- Retain the existing CLI and headless simulation tools.

The graphical application must never become a second implementation of the game rules. All financial transactions, legal actions and game outcomes remain authoritative within the engine.

## **5.2 — Retro interface toolkit, display and menus**

Develop reusable graphical components with a consistent DOS-era appearance.

The toolkit will include rectangular buttons, menus, dialogs, selection lists, dropdowns, numeric fields, scrollable panels, checkboxes, progress bars, keyboard focus indicators and contextual help.

### **Display**

- Black or nearly black backgrounds.
- Crisp monospaced typography.
- Sharp rectangular borders and restrained colors.
- Resizable windows and fullscreen support.
- Widescreen and 4:3 compatibility.
- Automatic scaling of board, text and controls.
- Optional interface scaling adjustment.
- Remember window size, position and fullscreen state.
- Provisional minimum resolution of 1024 × 768, subject to usability testing.

### **Menus**

| Menu       | Functions                                                          |
| ---------- | ------------------------------------------------------------------ |
| Game       | New, Continue, Load, Save, Save As, Quit                           |
| Rules      | Current rules, rule configuration, presets, Advanced Game Controls |
| Players    | Profiles, portfolios, AI configuration, controller substitution    |
| Property   | Construction, mortgages, trading, property information             |
| Statistics | Current game, historical statistics, game history                  |
| Options    | Display, sound, animations, pacing, shortcuts                      |
| Help       | Rules, controls, cheating mechanics, About                         |

The menu bar is normally hidden, revealed by Alt or moving the mouse to the upper edge. A permanently visible menu bar is optional.

### **Keyboard shortcuts**

| Shortcut     | Action                          |
| ------------ | ------------------------------- |
| Space        | Contextual gameplay progression |
| Escape       | Close or cancel current submenu, dialog or pending interaction first; otherwise exit fullscreen |
| Alt          | Reveal menu bar                 |
| Ctrl+N       | New game                        |
| Ctrl+O       | Load game                       |
| Ctrl+S       | Save game                       |
| Ctrl+Shift+S | Save As                         |
| F5           | Quick Save                      |
| F9           | Quick Load                      |
| F11          | Toggle fullscreen               |
| F1           | Help                            |
| Pause        | Pause or resume AI progression  |

Shortcuts will be configurable, with an option to restore defaults. Contextual letter shortcuts will be extensively used.

## **5.3 — Board rendering and player presentation**

Implement the agreed rectangular, full-width perimeter board.

Conceptual layout only. Actual property names, positions and colors will be rendered from engine board definitions.

### **Board ownership indicators**

| Property status | Background    | Text  |
| --------------- | ------------- | ----- |
| Unowned         | Black         | Grey  |
| Owned           | Owner's color | White |
| Mortgaged       | Owner's color | Grey  |
| Unmortgaged     | Owner's color | White |

The original property-group color remains visible regardless of ownership. Railroads and utilities follow the same ownership conventions.

Houses are green and hotels are red. Player tokens have distinct shapes, player colors and contrasting outlines. Upright, beveled tokens have a shaded foot and stand taller than they are wide; reserved label and building regions remain separate. Multiple tokens occupying the same square remain individually visible using adaptive packing.

Jailed players must be visually distinguishable from players who are merely visiting.

### **Central playing area**

The interior of the board is divided into three sections:

- **Left:** Players, cash balances, ownership summaries, current player indication and current player's net worth.
- **Center:** Dice, current action, transaction controls and scrollable game log.
- **Right:** Selected property, title deed, ownership, rent schedule, mortgage status and construction information.

Clicking a property displays its information without advancing the turn. Clicking a player opens their portfolio.

Larger transaction dialogs may occupy the board's interior while keeping the perimeter visible whenever practical.

### **Historical income tax**

When a player must choose between the fixed historical income tax and the percentage-based alternative, that player's calculated net worth must be temporarily hidden throughout the interface, including portfolios and statistics.

Individual assets and cash remain visible. Calculated net worth becomes available again after the decision.

## **5.4 — New Game configuration and rule presets**

Provide a centralized New Game screen rather than requiring players to configure the game through multiple independent menus.

The screen includes board selection, two to six players, human or AI control, names, colors, token selection, AI difficulty, personality selection, rule presets and game initiation.

The USA/UK selection is remembered. AI-specific fields are disabled for human players.

### **Rule configuration categories**

| Category                | Contents                                                                |
| ----------------------- | ----------------------------------------------------------------------- |
| General & Economic      | Starting cash, GO payment, bank supply, taxes, Free Parking             |
| Property & Construction | Building restrictions, limits, mortgages, auctions, construction timing |
| Jail & Trading          | Jail rules, trading permissions and timing                              |
| Cards & Decks           | Card editions and deck behavior                                         |
| Game Length & Victory   | Standard, short and timed games; anti-stalemate controls                |
| Special Rules           | Speed Die, cheating and other optional mechanics                        |
| Advanced Game Controls  | Explicit setup-only authorization                                       |

All existing engine-supported options must be represented.

### **Defaults and presets**

Maintain three distinct concepts: factory defaults, locally saved defaults and named rule presets.

Each configuration dialog provides OK, Cancel, Restore Defaults and Save as Default. Restoring factory defaults affects only the current category. Saving a category as default must not overwrite unrelated categories.

The main New Game screen provides Save All as Default. Previous player lineup information is remembered independently of rule presets.

Active game rules remain embedded in saved games.

## **5.5 — Gameplay controller and turn progression**

Space is the primary gameplay key.

An ordinary turn involving an owned property should generally require only two Space presses: one to roll and one to advance to the next player after resolution.

An unowned property requires an explicit purchase decision. The buttons are:

- **Buy**
- **Decline & Auction**, when auctions are enabled.
- **Decline**, when auctions are disabled.

Use one contextual purchase question, with property name and price and explicit **Yes (Y)** and **No (N)** buttons. Y buys when legal; N automatically uses the configured decline/auction alternative. Mouse buttons and contextual Y/N shortcuts perform the same action. Apply this convention where appropriate to other binary decisions (including trade responses). Space must not accidentally select a purchase decision.

Doubles, jail decisions, card choices, Speed Die decisions and other exceptional actions receive appropriate contextual controls.

The 5.5 desktop correction ensures both Chance and Community Chest edition selectors wrap through the available editions in either direction, omitting Custom when its own deck has not been loaded. Imported custom definitions remain available for reselection within the current New Game draft without being embedded in built-in deck settings. Actual drawn card descriptions from both human and AI turns must appear in the game log. The separate graphical card acknowledgement is scheduled for 5.9.

The approved gameplay layout uses a white center (Players, Turn, Property) with black text, light grey controls, dark teal headings and amber focus outlines. The New Game screen, rule categories and preset pages use the same light palette. Retain the existing dark board perimeter, player ownership colors, menu bar and other in-game dialogs.

Holding Space must never advance multiple gameplay stages. Repeated keyboard events are ignored where a fresh deliberate press is required.

### **Engine integration**

The graphical controller must explicitly enable and correctly manage the transaction windows introduced in checkpoint 4.10.

Construction and trading must respect their independently configured timing rules. Closing transaction windows must not introduce unnecessary additional Space presses.

Human players may interrupt AI progression to perform legally permitted financial transactions. Opening an eligible transaction dialog pauses further progression until the dialog closes.

Unresolved landings, payments, auctions and other atomic transactions must remain protected.

## **5.6 — Construction, mortgages and property management**

The main playing area provides three financial controls:

- Buy/Sell Houses
- Mortgage/Unmortgage
- Trade

Construction and mortgage controls open separate operation choices.

Buying houses, selling houses, mortgaging and unmortgaging each use a dedicated operation mode. A property shortcut must never toggle automatically between opposite financial operations.

### **Letter-based property selection**

Properties are assigned letters in board order when the dialog opens.

For example, a player owning Mediterranean Avenue and Baltic Avenue could press A and B alternately to develop both properties rapidly.

Each deliberate keypress immediately executes one legal transaction. The dialog remains open, updating cash, building counts and bank inventory immediately.

There is no individual confirmation for routine construction or mortgage transactions.

Letter assignments remain fixed while the dialog is open. Ineligible properties become disabled rather than causing subsequent letters to shift. Invalid actions receive a brief inline explanation.

All existing construction, mortgage, inventory and debt rules remain enforced by the engine.

### **Purchase financing**

When a human lands on an unowned property, the mortgage dialog must be available for legal purchase financing, even if the player cannot currently afford the list price. Only the engine-authorized financing player may access permitted transactions. Raise cash by mortgaging eligible holdings, update the available cash and purchase eligibility immediately, then close the dialog to return to the same unresolved property purchase. Opening or closing the dialog must not buy, decline, start an auction, roll dice, or advance the turn. The pending purchase and all other players' transactions remain protected. Debt and auction-specific financing receive their full treatment in 5.8.

### **House and hotel graphics**

Replace flat rectangles with original three-dimensional-looking building pieces in the agreed retro board design. Green houses and red hotels must have clearly recognizable pitched roofs, shaded walls, contrasting lit/dark faces and visible depth, with a distinct larger hotel silhouette. Fit the pieces in board squares on all supported window sizes, keeping property names, ownership colors, tokens and house counts legible. Preserve the authoritative engine building state and the existing color conventions.

The taller standing tokens are approved and should not be shrunk simply to
accommodate buildings. At 5.6, evaluate an expanded property-group color band
as the dedicated house/hotel area: broaden the top/bottom horizontal bands
vertically and side bands horizontally, with the shaded buildings inside the
color area. Give all developable streets consistent band geometry even before
construction, so names, prices and tokens do not jump as buildings are added.
Contrast outlines and shading must distinguish green houses on green bands and
red hotels on red bands. Railroads and utilities use the same band thickness for visual consistency, retaining their existing colors without displaying buildings.
Test actual building silhouettes together with the approved upright tokens,
including several occupants on a fully developed property, and retain readable
property names, ownership fills, mortgage indicators and clear development
counts. Choose the exact band thickness and orientation from the rendered
results, not before the buildings exist; use a different reserved building
region if wider bands compromise readability or proportions. The approved token
and light-center design should otherwise remain unchanged. Reassess the final
proportions in checkpoint 5.16.


## **5.7 — Trading and AI negotiation interface**

Implement a two-sided trade editor supporting multiple assets in both directions.

The interface includes partner selection, property selection, direct cash entry, Get Out of Jail Free cards, mortgage indicators and applicable transfer costs.

Trades are assembled before submission and executed atomically upon acceptance.

Counteroffers preserve the existing proposal so the player can modify disputed terms without reconstructing the entire trade.

AI responses should be brief, personality-dependent and reflect the actual strategic reason behind the decision. Responses must not expose precise valuation thresholds or make the AI unnecessarily predictable.

The capital-aware trading strategy implemented in checkpoint 4.11 remains authoritative.

**Potential engine extension:** expose structured AI negotiation reasons to the graphical application. The GUI should translate these into varied, appropriate messages rather than inventing reasons unrelated to the AI's actual decision.

## **5.8 — Auctions, debt resolution and bankruptcy**

### **Auctions**

Display the property, current bid, leading bidder and remaining participants within the central playing area.

Support direct numeric bidding, a minimum-increment shortcut and a withdrawal shortcut. The existing minimum opening/increment rules are lower bounds, not forced bid amounts. Improve AI bidding to select strategically justified larger bids within its valuation, liquidity and legal bid constraints rather than always increasing by the minimum. Preserve the configurable $1 opening/increment option.

The original player declining the property remains eligible to bid. Passing permanently withdraws the bidder from that auction. The highest bidder does not bid against themselves.

Auctions conclude automatically when the winner is determined. If nobody bids, the property remains unowned.

AI auction bids have an independently configurable delay, with a default of one second and an instant option.

### **Debt resolution**

Automatically display the creditor, amount owed, available cash and remaining shortfall.

Provide access to legal construction sales, mortgages and trades. Update the shortfall immediately following each transaction.

Once sufficient funds become available, the engine automatically settles the debt.

There is no automatic fundraising button for human players. Bankruptcy requires explicit confirmation because of its irreversible consequences.

## **5.9 — Animation, sound and gameplay pacing**

All presentation timing must be independent of the engine's authoritative game state.

### **Token movement**

Optional square-by-square movement, without elaborate transitions or bouncing effects.

| Movement speed     | Proposed delay per square |
| ------------------ | ------------------------- |
| Very Fast          | Instant                   |
| Fast               | 80 ms                     |
| Normal (default)   | 200 ms                    |
| Slow               | 350 ms                    |
| Very Slow          | 500 ms                    |
| Animation disabled | Instant                   |

These timings were revised after 5.3 desktop feedback; initial square-by-square dice movement was implemented in the 5.3 correction. The remaining 5.9 work retains its original scope, including richer movement metadata for cards and other special movements.

At Normal speed, animate the dice faces briefly (initial target approximately 600 ms) before displaying the authoritative engine result and starting token movement. Visual dice faces must not consume gameplay RNG or misrepresent the final roll. Dice animation is independently configurable. Disabling token movement animation does not require disabling dice animation or financial transaction graphics.

### **Chance and Community Chest card presentation**

Display the complete text of the actual drawn card in a dedicated graphical card, visibly distinguishing Chance from Community Chest and identifying the drawing player. This applies to both human and AI turns and to chained card draws. Card reading is an explicit acknowledgement, not a timed animation: progression must remain paused until the player deliberately presses Space or clicks Continue. There is no reading time limit, regardless of game speed or animation preferences; the timed-game clock must also be paused during the acknowledgement. Holding Space must never acknowledge multiple cards, and the acknowledgement must not simultaneously roll, end a turn, answer a card choice or confirm another decision. Preserve the actual card text in the game log; never expose undrawn cards or deck order. Integrate the card presentation event with the existing controller sequencing so the display does not reapply the engine effect, lose pending decisions, or change RNG behavior.

### **AI progression**

AI players perform their turns automatically. Significant AI actions have a configurable delay, initially one second. Routine financial transactions remain immediate.

Movement speed, dice animation, auction pacing and general AI pacing are independently configurable.

Headless simulation remains completely free of graphical delays.

A separate Fast Mode (Options menu, Gameplay Pacing dialog, rebindable F8) temporarily bypasses presentation delays, animations and sound; AI card acknowledgments, trades and auctions proceed autonomously. Human choices, card acknowledgments and rent-detection windows remain unchanged. Bounded per-frame AI batches yield to the SDL event loop for responsive pause and cancellation. Normal pacing preferences are stored separately and restored when Fast Mode is disabled; Fast Mode itself starts off on launch. A victory still requires an explicit choice to continue solo or end the game. Expanded dropdowns are rendered on top of other controls with reserved popup input.

### **Sound effects**

Use original retro electronic effects inspired by PC speaker and early Sound Blaster audio.

| Event              | Sound direction                    |
| ------------------ | ---------------------------------- |
| Dice roll          | Dice rattling                      |
| Token movement     | Soft electronic tick per square    |
| Passing GO         | Ascending chime                    |
| Property purchase  | Cash register                      |
| Receiving money    | Coin chime                         |
| Paying money       | Descending tone                    |
| Construction       | Hammering                          |
| Auction bid        | Short electronic beep              |
| Auction completion | Gavel                              |
| Going to jail      | Descending tone and metallic clang |
| Bankruptcy         | Somber descending tone             |
| Victory            | Brief fanfare                      |

Sound effects are enabled by default, with master volume, master disable and individual sound category controls.

**There will be no background music.**

### **Financial transaction graphics**

Rent payments produce a brief graphical dollar bill moving from the paying player's financial panel to the receiving player's panel.

Cash balances update immediately. The graphic is nonblocking and independently configurable.

The absence of this normal payment behavior also forms part of the cheating detection mechanic.

### **Engine integration**

Review engine movement and transaction events to ensure the graphical controller can accurately distinguish ordinary movement, backward movement, teleportation, jail transfers and financial transactions.

Extend event metadata where necessary without moving presentation logic into the engine.

## **5.10 — Cheating engine integration and detection**

Cheating remains an optional rule, disabled by default, with the existing restriction of no more than one human player.

Each player has a configurable, limited number of cheating attempts. The existing default is five attempts per player.

AI cheating decisions and detection probabilities remain governed by their personalities.

### **Mandatory disclosure during setup**

When enabling cheating, the player must receive a clear explanation of:

- How cheating attempts work.
- The limited number of available attempts.
- How to attempt rent evasion.
- How to detect an AI player's attempted rent evasion.
- The significance of missing payment sounds, graphics and balance changes.
- The applicable keyboard shortcuts and time limits.
- The consequences of successful and unsuccessful cheating.

This information remains accessible through the Rules and Help menus.

The mechanics are fully disclosed. Individual AI cheating attempts are not announced.

### **Human player attempting to cheat**

When an eligible human player owes rent to an AI player, display a five-second decision dialog.

## **RENT PAYMENT**

Rent owed to Michael

# **$450**

Cheating attempts remaining: 3 of 5

[SPACE] Pay Rent

[C] Attempt to Cheat

Rent will be paid automatically when time expires.

Illustrative dialog layout.

Both actions are available through the keyboard and mouse. Expiration automatically initiates normal rent payment.

If cheating is disabled, the player has exhausted their attempts, or cheating is otherwise unavailable, rent payment remains automatic without this dialog.

### **AI attempting to cheat a human**

When an AI player attempts to evade rent owed to the human player:

- No payment sound occurs.
- No dollar bill graphic appears.
- No rent-related balance changes occur.
- No announcement, countdown or warning reveals the attempt.
- The human has ten seconds to detect the attempted evasion.
- Pressing Space at any point during those ten seconds successfully challenges the attempt.
- A successful challenge results in full rent collection, including ordinary debt resolution if necessary.
- Expiration without a challenge results in successful rent evasion.

The original five-second observation period is not a mandatory waiting period. An observant player can challenge immediately.

The challenge keypress must be consumed without advancing gameplay.

Only the property owner may challenge a cheating attempt.

AI-to-AI cheating is resolved immediately without artificial waiting periods.

### **Pause behavior**

Pausing is permitted at safe gameplay boundaries throughout the game.

When Pause is pressed during an unresolved action, display the generic message:

**Pause pending — waiting for current action to complete.**

The game pauses automatically after the current action resolves.

This behavior applies generally, rather than specifically to cheating. It reduces the possibility of pause behavior revealing an attempted rent evasion, although it cannot eliminate that possibility entirely.

### **Required engine changes**

- Modify the existing two-stage human detection window to permit challenges immediately and throughout the full ten seconds.
- Support the five-second human cheating decision window.
- Ensure timed decisions, challenge eligibility and pending actions remain authoritative and cannot be bypassed.
- Preserve cheating attempts, audit records and pending decision state through save and restore.
- Prevent controller substitution from replenishing cheating attempts.
- Ensure graphical and headless execution produce consistent rule outcomes.

Engine save format v14 preserves the prepared rent obligation and elapsed decision time; older saves migrate with no human decision pending. In 5.13, GUI save/load must defer at a generic safe boundary for unresolved actions, rather than expose an AI evasion attempt or let a player reset a decision clock.

## **5.11 — Player profiles, names and controller substitution**

### **Human profiles**

Maintain persistent local human player profiles with unique identifiers.

Profiles include display name, preferred token, preferred color and historical statistics.

New Game allows selection of an existing profile, creation of a new profile or guest participation.

Guest players do not accumulate persistent personal historical statistics.

Checkpoint 5.11 uses a small versioned local profile file with atomic replacement, consistent with saved lineup and rules storage. No new database dependency is needed for the profile registry; durable historical result storage/aggregation is addressed in 5.14. The profile selector is available beside a human seat name (Guest/Saved); guests have ID zero. The current profile is preselected and linked names cannot be accidentally edited into guest names. The manager is also accessible from Players > Profiles, supports create, rename, preference editing and confirmed deletion, and requires explicit selection to link a profile in New Game. Registry v2 preserves a monotonic identifier high-water mark through deletion (including empty registries), so an old saved game cannot be attributed to a newly created profile by reusing an ID. Deleted profiles are excluded from future aggregate attribution; immutable individual game records retain their original IDs.

### **AI player names**

Maintain a built-in pool of approximately 100–150 ordinary male and female names.

Names are assigned randomly without duplication within a game. Players may select an alternative name or enter a custom name.

Custom AI names are retained in the saved game but are not permanently added to the built-in name pool or human profile database.

An AI player's name has no influence on personality, difficulty, luck or strategic behavior.

### **Controller substitution**

Allow human-to-AI and AI-to-human substitution during ordinary gameplay, independently of Advanced Game Controls.

This is accessible through the Players menu and takes effect at a safe gameplay boundary.

The replacement inherits the complete existing player state, including cash, properties, buildings, mortgages, debts, jail status, cards and remaining cheating attempts.

No new financial or gameplay advantage is granted.

### **Required engine changes**

- Separate ordinary controller substitution from the existing Advanced Game Controls authorization requirement.
- Validate substitutions against active rules, including the cheating engine's human-player restriction.
- Support persistent human profile identifiers where necessary.
- Record controller substitutions in game history and saved games.
- Track whether a participant changed controller type during competitive gameplay.
- Preserve existing restrictions on advanced AI modifications and luck adjustments.

Checkpoint 5.11 records profile IDs and competitive controller-type changes in engine save format v15. Older saves migrate with guest IDs and infer prior controller switches from embedded audit history. Ordinary substitutions can queue until a pre-roll boundary; they retain the remaining attempt and authorized luck budgets. The initial public release will be designated a beta, following the remaining checkpoints and final validation.

Participants who switch between human and AI control are excluded from both human and AI aggregate historical statistics for that game. The individual game record remains available.

## **5.12 — Victory and post-victory solo gameplay**

Introduce an explicit option to continue playing after winning a competitive game.

# **VICTORY!**

You are the last remaining player.

Final cash

# **$24,750**

Net worth

# **$38,920**

Continue Playing

End Game

Illustrative victory screen with example financial results.

### **Solo continuation**

The winner retains the entire board and existing financial position.

The remaining player can:

- Continue rolling dice and moving around the board.
- Collect GO payments and Free Parking payouts.
- Draw and resolve cards.
- Purchase remaining unowned properties.
- Construct and sell buildings.
- Mortgage and unmortgage properties.
- Save and restore the continuing game.
- Switch between human and AI control.

Existing active rules remain applicable wherever meaningful with one remaining player.

With unlimited bank money and both anti-stalemate move limits disabled, the player can continue accumulating money without an artificial move-count termination.

This explicitly supports experiments such as continuing alone with a $5,000 Free Parking payout and observing how much wealth can accumulate.

### **Required engine changes**

This is a substantial engine extension.

- Separate competitive victory from irreversible game termination.
- Introduce an explicit post-victory solo gameplay state.
- Prevent repeated victory detection from interrupting solo turns.
- Adapt turn progression to a single remaining active player.
- Correctly resolve cards and transactions involving other players when no other active players remain.
- Prevent eliminated players from being reintroduced accidentally.
- Preserve the original competitive result independently of continuing gameplay.
- Extend save serialization and validation to support solo continuation.
- Review financial arithmetic and counters for extremely long games and exceptionally large balances.
- Ensure bankruptcy and applicable termination conditions remain valid during solo play.

The original competitive result is finalized before entering solo mode. Subsequent wealth accumulation must not modify competitive historical statistics.

Checkpoint 5.12 freezes the first settled competitive outcome, financial and square statistics, controller/personality identity and audit boundary in save format v16. Pre-v16 completed games are migrated with an explicitly inexact snapshot, since post-victory activity may already have occurred. The normal victory dialog offers continuation only for a last-survivor game, with no advanced-controls permission required. Game > End solo play is available at a safe pre-roll boundary. Save-file engine support is included here; GUI Save/Load and duplicate-proof historical recording remain 5.13 and 5.14 respectively. Regression coverage includes repeat $5,000 Free Parking payouts across more than 10,000 solo moves, real property transactions, controller substitution and save/restore.

## **5.12.1 — In-game rule configuration**

Rules > Edit current rules (also accessible from Current rules) opens a separate live-game draft using the existing rule catalog. All rules are visible by category; setup-only rules and advanced-only rules without prior authorization are read-only. State-validated changes use the engine's atomic validation. No defaults or presets are modified. The review displays old and new values, and explicit confirmation applies the validated change and records it in the audit history and game log. Cancel leaves the game unchanged.

If a decision or animation is pending, the request queues for the next safe pre-roll boundary, including during Fast Mode, without answering any human decisions or interrupting a rent challenge. The menu can cancel a queued request. Rules may also be changed during post-victory solo play without changing the frozen competitive result; disabling solo continuation explicitly ends the session. Save/restore uses the existing rule and audit serialization.

## **5.13 — Save management and application persistence**

Provide a complete graphical save-management interface.

### **Save functionality**

- Unlimited named saves, subject to available storage.
- Save and Save As.
- Quick Save and Quick Load.
- Automatic saves enabled by default after each completed player turn.
- Configurable autosave behavior.
- Separate autosave storage that never overwrites manual saves.
- Continue option on the opening screen.
- Confirmation before overwriting or deleting existing saves.

The save browser displays player names, board edition, save date, elapsed game time and current turn information.

Saved games preserve complete authoritative game state, including rules, AI personalities, luck settings, cheating attempts, pending decisions, audit history, controller substitutions and post-victory continuation.

Application preferences such as window size, animation speed and sound volume remain independent of saved games.

### **Required engine changes**

Introduce versioned save migrations for all new persistent engine state introduced during Phase 5.

Older supported saves must remain loadable. New save fields must receive appropriate defaults during migration.

Saving and restoring must not duplicate financial transactions, replenish cheating attempts or repeat completed competitive results.

Checkpoint 5.13 adds named manual saves, separate single Quick Save and rotating latest Autosave files, a startup Continue option, and contextual Save/Discard/Cancel before replacing or exiting an unsaved game. Manual overwrites (including Quick Save) and deletion require explicit confirmation. The browser lists newest saves first, with player names, board, timestamp, elapsed time and current turn. Failed loads never replace the active game. The existing version-16 engine payload remains unchanged; a checksummed version-1 graphical session envelope additionally preserves seat colors/shapes, active elapsed time, pending human end-turn acknowledgment and victory acknowledgment. Older native engine saves load with default presentation. Transient animations, unconfirmed transaction drafts, game-log display history and interface preferences are not serialized. Timed rent decisions and unresolved automatic actions defer file operations without exposing hidden information. Autosave is enabled by default, separately configurable in Options, and occurs at settled player-turn boundaries; Fast Mode coalesces disk writes to at most once per second. Historical result deduplication remains 5.14.

## **5.14 — Current and historical statistics**

### **Current game statistics**

Display available statistics for all participants, including bankrupt players.

Statistics include cash, net worth, property holdings, rent paid and received, income, taxes, construction, dice distributions, doubles, board visits, jail visits and turns, auctions and trades.

The historical income tax net-worth restriction applies throughout these displays.

### **End-of-game summary**

Present the final standings, winner, game duration, turn count and financial performance of all participants.

Record the competitive result once, before any optional solo continuation.

### **Historical human statistics**

Maintain aggregate statistics associated with persistent human profiles.

Guest participation is not attributed to a permanent profile.

### **Historical AI statistics**

Maintain separate aggregate categories for standard and randomized AI personalities.

| Standard AI | Randomized AI   |
| ----------- | --------------- |
| Easy        | Random — Easy   |
| Normal      | Random — Normal |
| Hard        | Random — Hard   |
| Stupid      |                 |

Randomized personalities are tracked only in aggregate by difficulty. Individual randomized combinations do not receive separate historical records.

Manually customized AI personalities are excluded from aggregate AI statistics. Restoring a modified personality to its original settings does not retroactively restore eligibility.

Changing an AI player's display name does not affect statistical eligibility.

### **Statistical classification**

| Circumstance                              | Treatment                                               |
| ----------------------------------------- | ------------------------------------------------------- |
| Ordinary competitive game                 | Normal historical statistics                            |
| Advanced Game Controls enabled but unused | Normal historical statistics                            |
| Actual advanced intervention              | Separate from ordinary statistics                       |
| Human-to-AI or AI-to-human substitution   | Affected participant excluded from aggregate statistics |
| Manually customized AI                    | Affected AI excluded from aggregate statistics          |
| AI-only game                              | Separate statistical category                           |
| Post-victory solo continuation            | Original competitive result unchanged                   |

Historical statistics default to games involving human players. AI-only statistics remain separately accessible, primarily for diagnostic interest.

### **Interpretation**

Historical AI results are descriptive, not definitive measurements of AI quality.

Human skill, opponent selection, player count, house rules, natural randomness and software revisions all influence results.

Controlled, seeded simulations remain the primary instrument for evaluating AI difficulty and strategic performance.

### **Required engine and persistence changes**

- Track actual advanced interventions independently of whether Advanced Game Controls were merely enabled.
- Preserve statistical eligibility across save and restore.
- Track controller substitutions and AI personality modifications.
- Capture an immutable competitive result at victory.
- Prevent duplicate historical recording when a completed game is reloaded or continued.
- Persist sufficient game metadata to distinguish statistical categories.

Checkpoint 5.14 implements live per-seat financial, holding, construction, movement-dice, jail, turn, auction, trade and arrival statistics and a scrollable victory summary. Native save v17 appends activity counters and setup customization flags; earlier saves retain their previous finance and arrival counters and explicitly mark missing activity as partial. Graphical envelope v2 preserves competitive duration independently of subsequent solo play. History is recorded outside manual and automatic saves, as checksummed native snapshots, once per initial game seed (including old saves). The first competitive outcome wins even if an earlier save is replayed into another result; explicitly replayed seeds intentionally share a lineage. History is grouped by human participation, intervention and board/currency, with ordinary human games selected initially. Guest seats, switched controllers and customized AI are excluded from aggregate records; distinct randomized difficulties are tracked in aggregate. Advanced permission alone, cosmetic color edits, diagnostic logging and solo continuation do not classify a game as intervened. Policy edits are sticky in the competitive audit prefix, and post-victory edits cannot modify classification. Older inexact competitive results are visible in a separate non-aggregate legacy category. Publication uses a staged file and an atomic no-replace hard link, requiring a history filesystem supporting hard links; errors are reported in the game log. Historical results and profiles are local, not shared between machines.

## **5.15 — Functional integration audit and missing control implementation**

Phase 5 is not complete merely because the graphical application can display a board and play a basic game.

Every existing game function must be accessible through the graphical interface, and all new engine functionality must be independently tested.

### **Functional integration inventory**

| Area         | Acceptance requirement                                           |
| ------------ | ---------------------------------------------------------------- |
| Board        | Correct USA and UK property definitions and positions            |
| Setup        | Every supported game rule configurable                           |
| Gameplay     | Complete games playable using keyboard or mouse; complete actual card text and untimed manual acknowledgement |
| Construction | Rapid letter-based transactions without repeated confirmations; legible shaded houses and hotels |
| Mortgages    | Separate operation modes preventing accidental toggling; legal financing returns to pending purchase |
| Trading      | Multi-asset trades, counteroffers and AI negotiation             |
| Auctions     | Human and AI participation with configurable pacing              |
| Debt         | Complete financial recovery and bankruptcy handling              |
| Cheating     | Disclosed mechanics, concealed attempts and immediate challenges |
| Substitution | Human and AI controller changes without advanced authorization   |
| Advanced     | Authorized and audited pre-roll edits, manual intervention, diagnostic export and ordinary confirmed resignation |
| Help         | Working rules, AI configuration and rent-evasion documentation |
| Solo play    | Continued gameplay following competitive victory                 |
| Saves        | Accurate restoration of ordinary, pending and solo gameplay      |
| Statistics   | Correct classification and duplicate prevention                  |
| Display      | Resizable, fullscreen, widescreen and 4:3 usability              |
| Sound        | Configurable retro effects without background music              |
| Performance  | Fast, responsive gameplay without unnecessary delays             |

Close missing functional routes and run targeted regressions plus the four CI configurations at this checkpoint. Do not treat this as final manual acceptance: visual implementation remains in 5.16, followed by comprehensive testing in 5.17.

## **5.16 — Final visual implementation and refinement**

After all functional integration work in 5.15, perform a dedicated visual
checkpoint on the complete graphical game, not just the initial board mockup.
The maintainers review real screenshots and live play on USA and UK boards.
Correct remaining layout, legibility, proportions and visual consistency
issues before considering Phase 5 complete.

- Board perimeter: review property names and prices, consistent color bands,
  ownership and mortgage readability, all houses/hotels, upright player
  tokens, shared spaces with up to six tokens, and distinct jail/visiting
  areas. Check crowded developed squares at every side of the board.
- Consider original dimensional retro icons for Jail, Go to Jail, Free Parking,
  GO, railroads, utilities, Chance, Community Chest and tax spaces. Keep labels,
  token placement, ownership and building graphics readable; defer this artwork
  until this final visual checkpoint.
- Try a vertical Jail / Just Visiting divider, subject to readable labels and
  tokens. Use orange Chance and yellow Community Chest card treatments, with
  space for independently designed illustrations; no commercial artwork.
- Center and setup: preserve the approved light background, dark text,
  hierarchy, dice, information panels, and controls; use the same treatment
  consistently on all relevant New Game pages. Ensure panel contents fit
  without awkward wrapping, collisions or accidental truncation.
- Dialogs and gameplay overlays: inspect construction, mortgages, trades,
  auctions, debt, cards, cheating, menus, saves, profiles, victory and
  statistics in their real gameplay context. Long card descriptions,
  player names, balances and rule values must remain readable, with usable
  scrolling where necessary; card acknowledgement must remain deliberate.
- Test wide-screen, 4:3, minimum supported size, resizable and fullscreen
  modes and all supported UI scaling ranges, with two through six players.
  Ensure controls, focus, disabled states, keyboard shortcuts and visual
  feedback are consistent and readable, including under crowded conditions.
- Check color contrast and distinguishing outlines when piece, building and
  property/owner colors coincide. Preserve the independent retro design,
  responsiveness and clarity rather than adding needless decoration.
- Capture representative screenshots and conduct manual desktop testing;
  correct observed clipping, overlapping, illegible text and inconsistent
  spacing/proportions. Add suitable automated geometry/rendering regressions
  and rerun all four CI configurations after the corrections.

Maintainer review of appearance is required; comprehensive acceptance follows in 5.17.

## **5.17 — Comprehensive regression, manual acceptance and beta readiness**

After functional integration and visual refinement, run the complete acceptance
matrix from 5.15 against the finished graphical interface. Include clean consumer
builds, all supported screen sizes, both boards and a range of player counts.
Document known limitations and classify outstanding issues before a beta release.

### **Regression and stress testing**

Retain all existing engine tests and add targeted coverage for new functionality.

Testing must include deterministic AI simulations, graphical controller state transitions, repeated keyboard input, transaction timing, save migrations, timed cheating decisions, controller substitution, historical statistics eligibility and extended solo games.

Particular attention must be given to exceptionally large cash balances, financial overflow protection and long-running games without artificial move limits.

All four existing Linux and Windows Debug and Release CI configurations must pass.

Manual graphical acceptance testing is also required because automated engine tests alone cannot establish graphical usability or gameplay responsiveness.

## **3. Consolidated engine modification register**

This register explicitly identifies the engine work arising from our Phase 5 discussions so that it is not overlooked during graphical development.

| ID    | Engine requirement                                                         | Checkpoint |
| ----- | -------------------------------------------------------------------------- | ---------- |
| E5.01 | Graphical controller integration and transaction window management         | 5.1, 5.5   |
| E5.02 | Movement and financial event metadata, where necessary                     | 5.9        |
| E5.03 | Structured AI negotiation reasons                                          | 5.7        |
| E5.04 | Human interruption of AI progression at legal transaction boundaries       | 5.5        |
| E5.05 | Five-second human cheating opportunity                                     | 5.10       |
| E5.06 | Immediate challenge eligibility throughout the ten-second detection window | 5.10       |
| E5.07 | Safe pause boundaries and pending pause handling                           | 5.5, 5.10  |
| E5.08 | Timed cheating decision persistence and validation                         | 5.10       |
| E5.09 | Ordinary controller substitution independent of Advanced Game Controls     | 5.11       |
| E5.10 | Controller substitution history and statistical eligibility                | 5.11       |
| E5.11 | Persistent human profile identification                                    | 5.11       |
| E5.12 | Post-victory solo gameplay state                                           | 5.12       |
| E5.13 | Single-player turn progression and card resolution                         | 5.12       |
| E5.14 | Extended financial arithmetic and overflow validation                      | 5.12       |
| E5.15 | Immutable competitive victory result                                       | 5.12, 5.14 |
| E5.16 | Actual advanced intervention tracking                                      | 5.14       |
| E5.17 | AI personality modification and statistical eligibility tracking           | 5.14       |
| E5.18 | Versioned save migrations for new engine state                             | 5.13       |
| E5.19 | Duplicate competitive result prevention                                    | 5.13, 5.14 |

Some requirements may already be partially supported by the existing engine. Their inclusion in this register establishes an acceptance obligation, not an assumption that every item requires an entirely new implementation.

## **4. Scope boundaries**

The following remain outside Phase 5:

- Importable and editable custom boards.
- Comprehensive custom card and personality editors.
- Legacy DOS configuration import.
- Investigation of DOS saved-game compatibility.
- Replaceable visual themes.
- Extended player loan mechanics.
- Negotiated rent immunity.
- Additional victory conditions beyond the existing scope.
- Network multiplayer.

These remain assigned to Phase 6 or later extensions as previously planned.

## **5. Phase 5 completion gate**

Phase 5 is complete when the project provides a fully playable graphical game with the existing engine's functionality, all agreed graphical controls, the newly specified engine extensions, persistent profiles and statistics, reliable save management, complete regression protection and the visual refinement in 5.16 and comprehensive acceptance in 5.17.

The principal measure of success is not simply feature completeness. It is whether the game retains the **speed, responsiveness and simplicity that made the original DOS game enjoyable**, while removing its unnecessary limitations and providing substantially greater flexibility.

## **6. Plan status and outstanding technical decisions**

The consolidated plan above incorporates our design discussions, including the engine changes concerning cheating, controller substitution, historical statistics and indefinite post-victory solo gameplay.

The sixteen-checkpoint organization includes a dedicated final visual acceptance checkpoint after functional integration. SQLite, minimum display resolution and precise animation timings remain provisional technical choices.

The principal implementation details still requiring review are timed-decision save behavior, duplicate historical results when replaying earlier saves, and the exact engine interfaces necessary for graphical event presentation.

This is the consolidated development plan; individual checkpoint records document implementation and verification.