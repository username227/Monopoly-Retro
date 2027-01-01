# Checkpoint 5.9 — Animation, sound and gameplay pacing

- Controller exposes presentation-only paths distinguishing forward, backward and direct movement, including actual card destinations and jail transitions. Engine results and RNG remain authoritative. Dice faces use a deterministic display-only sequence for 650 ms, followed by the actual roll and token movement.
- Chance and Community Chest have distinct graphical cards inside the board interior with the drawing player's name and scrollable actual text. Space or Continue acknowledges exactly one card; no time limit, no timed-game clock progression, no automatic choice or subsequent draw. Headless/manual controller flow does not require acknowledgment.
- SDL3 audio uses independently authored short synthesized electronic effects, no external assets or music. Master enable, volume and category switches are persistent. Audio-device failure is nonfatal.
- Rent bill animation is based on a newly recorded, positive rent settlement, including funded debt payments (not inferred from a generic balance delta). Balances remain authoritative and animation is nonblocking.
- Movement timing, dice animation, financial animation, auction delay and AI decision delay are independently configurable; no graphical timing changes engine rules.

## AI acquisition financing correction

The cash-only acquisition policy from 4.2 remains the first choice. If it declines an unowned deed or passes an auction, Easy/Normal/Hard can now explore actual legal mortgages and complete a purchase or bid atomically. The incremental mortgage cost includes locked interest, lost portfolio rent (including group rent effects) and the loss of the development option on a complete street group. The funding plan prefers lower-cost collateral and stops when the exact acquisition is both valuable and preserves its recalculated cash reserve. It can use multiple mortgages, but never sells improvements or raises speculative cash for a future purchase. Failed plans leave the state unchanged; a successful auction bid may still be outbid, in which case the mortgage remains outstanding. Stupid retains the simpler strategy. The GUI logs newly mortgaged deeds before the corresponding purchase or bid. No rule, save schema, or card definitions change.

The jail-arrival sound is a 540 ms inharmonic steel slam with a broadband impact, bar vibration, latch bounce and short reflections. It still supersedes queued movement/dice sounds. Actual income and luxury tax settlement amounts (including funded debt payments) are now logged after payment, while the historical percentage option remains concealed before selection.

Jail-only peak gain increased from 0.45 to 0.80 at full master volume (about +5 dB); all other cue gains are unchanged. Escape now cancels the innermost active UI before exiting fullscreen, with no repeated cancellation from a held key. The configured fullscreen shortcut (F11 by default) still toggles fullscreen.
