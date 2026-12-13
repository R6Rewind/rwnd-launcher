# Anti-cheat

While the game runs, the RWND anti-cheat checks the game for cheats. RWND's servers also run their own checks, which are not described here. The anti-cheat code is not in this repository, so cheat makers cannot study it.

## What it collects

- Your PC's hardware identifiers, stored as hashes
- Windows security settings
- Details of the software loaded inside the game
- A fingerprint of the RWND launcher that started the game
- Samples of suspicious code found in the game's memory
- Counts of simulated input
- Basic details of programs that open the game or draw over it

## Hardware identifiers

When RWND's servers ask for it, the launcher reads hardware identifiers of your PC at Play, and the anti-cheat in the game reads them too. Each one is hashed with SHA-256 on your PC, so RWND receives the hash and never the identifier itself. The hashes go to RWND with the request that starts the game.

`src/core/device_identity.cpp` holds the hashing and `src/app/controller.cpp` shows where the launcher starts the read. Which identifiers are read is not shown here, so cheat makers cannot target them.

## How it is used

This data is used only to detect cheating and enforce bans. Only RWND staff can see it. It may be kept longer than other data so that bans keep working.

Full details are in the [Privacy Policy](https://rwnd.gg/legal/privacy).
