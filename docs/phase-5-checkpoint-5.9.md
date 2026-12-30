# Checkpoint 5.9 — Animation, sound and gameplay pacing

- Controller exposes presentation-only paths distinguishing forward, backward and direct movement, including actual card destinations and jail transitions. Engine results and RNG remain authoritative. Dice faces use a deterministic display-only sequence for 650 ms, followed by the actual roll and token movement.
- Chance and Community Chest have distinct graphical cards inside the board interior with the drawing player's name and scrollable actual text. Space or Continue acknowledges exactly one card; no time limit, no timed-game clock progression, no automatic choice or subsequent draw. Headless/manual controller flow does not require acknowledgment.
- SDL3 audio uses independently authored short synthesized electronic effects, no external assets or music. Master enable, volume and category switches are persistent. Audio-device failure is nonfatal.
- Rent bill animation is based on a newly recorded, positive rent settlement, including funded debt payments (not inferred from a generic balance delta). Balances remain authoritative and animation is nonblocking.
- Movement timing, dice animation, financial animation, auction delay and AI decision delay are independently configurable; no graphical timing changes engine rules.
