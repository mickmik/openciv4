# Caveman2Cosmos (C2C) in multiplayer: findings so far (2026-12-03)

A write-up for review and for whoever continues it: nothing here is final. The rendering fix
of section 5 and the test of section 4 (`tools/mp-local-test.sh`) come with it.

Status: **paused mid-investigation**. C2C joins and stays in sync on turn 0. Both copies then
crash at the first turn change of a network game. A rendering hang that blocked the joiner is
fixed in this branch.

Everything was tested on macOS (Apple Silicon), with a native build of C2C's game core
(`libCvGameCoreDLL-arm64.dylib`) and the engine of `net-eintr` (#26) with #30 on top. That has the
network code of #23, #24 and #26, but not #27/#28 (`multiplayer-room`/`multiplayer-drop`).

## 1. How openciv4 multiplayer works (what C2C has to fit into)

- `apps/oc4core/Net.{h,cpp}` is a TCP lockstep.
  - Every order goes to the host, which numbers frames and sends them to everyone.
  - Each game runs a frame's orders, then one `CvGame::update()`.
  - Every 30 frames each side sends `calculateSyncChecksum()` to the host, which compares them.
- Joining means loading the host's save. The host sends the file (`kWelcome`), the player loads
  it, then `GameSession::setupMultiplayer()` runs on every side. It does this:
  - sets the game type to `GAME_MP_LOAD` and turns on simultaneous turns;
  - makes the human seats `SS_TAKEN`, and makes `SS_TAKEN`/`SS_OPEN` seats `SS_COMPUTER`;
  - seeds Python's `random` from the sync seed.
- `kHello` (player to host) carries **only the wanted seat** (4 bytes). The host reads it with
  `payload.size() >= 4`, so the payload can be extended without breaking older builds.
- Development aids that already exist:
  - `OC4_MP_LOG=<file>`: each frame's orders and checksums.
  - `OC4_MP_CHECK_SCRIPT=<file.py>`: a Python script run at each check (re-read every time).
  - `OC4_MP_STATE_DIR=<dir>`: game/map/teams/players state dumps.
  - `tools/mp-crosstest.sh` and `tools/mp_compare.py`.

## 2. Gaps for "seamless" C2C multiplayer (nothing done yet)

1. **The joiner isn't switched to the host's mod.**
   - The menu's load path has `loadElsewhere()` (main.cpp): a save of another mod restarts the
     program in that mod (`startAgain(opt, mod, …)`).
   - The join path doesn't: it writes `joined.CivBeyondSwordSave` and calls `loadGame`. That
     fails if the player didn't already start C2C themselves.
   - Proposal:
     - Send the mod folder and a fingerprint in `kHello` (append after the seat).
     - On a mismatch, the host answers with a new message, e.g. `kWrongMod` with its mod folder
       and fingerprint, and **doesn't take the seat**.
     - The joiner, if it has that mod (`findMod`), restarts itself in it with `--join <same
       address> --seat <n>` and joins again.
     - Otherwise it shows a clear message ("the host plays Caveman2Cosmos <version>; install it").
2. **Nothing checks that both sides have the same mod version.**
   - C2C changes often (git revision), and a different XML/Python/core gives out-of-sync games.
   - Proposal: a fingerprint such as a hash of the core dylib plus the mod's XML/Python file
     list, sizes and times (or the C2C git revision if known). Compare it in the hello above.
3. Cross-platform play (Windows C2C core against macOS/Linux) is untested. It needs the same
   C2C revision and port, and float/rand determinism across compilers. That's the job of
   `mp-crosstest.sh`.

## 3. C2C's own core and multiplayer (read, not changed)

- C2C is multiplayer-aware:
  - `CvGame::isNetworkMultiPlayer()` reads `CvInitCore::getMultiplayer()`, which is true with
    `GAME_MP_LOAD`.
  - `calculateSyncChecksum()` returns 0 when not networked (Toffer, 2020), so it only gives real
    values in a network game.
  - Its random logging (`logRandomResult`, `logOOSSpecial`, "Multiplayer RNG Log") only runs when
    networked and logging is on. That's useful for out-of-sync hunting.
- No threads in C2C's core (no std::thread, boost::thread or OpenMP).
- Time-based code:
  - `GetTickCount` in viewports and a graphics refresh: UI only.
  - `CvGame.cpp:8584` reseeds the combat RNG with `timeGetTime()`, but only when **not**
    networked.
  - `CvPlayer.cpp:12068` is play time.
  - None of these look like sync risks.
- C2C names the player count `getMAX_PC_PLAYERS` (Python). The engine's start-up sample prints
  "no attribute getMAX_CIV_PLAYERS". That's harmless, but the engine's Python helpers must use
  the `_maxCivPlayers` fallback (as done in PR #31 for oc4menu/oc4wb).
- Unrelated, harmless: `apps/oc4core/Screens.cpp:179` calls `CvEraInfo.getCitySoundscapeSciptId`,
  which C2C removed. The result is an `AttributeError` at game start (city sounds); guard it.

## 4. Test results

Test: two copies on one Mac, host plus joiner on 127.0.0.1, offscreen (`--screenshot … --view-seconds …`).
- Map: Continents, SMALL, seed 7, 2 humans.
- Both run the same `OC4_MP_CHECK_SCRIPT`, which puts every human seat on AI autoplay at the same
  frame.
- Scripts: `tools/mp-local-test.sh` and `tools/mp/autoplay.py` (in this branch), for example
  `tools/mp-local-test.sh --civ4 <Civ4> --mod Mods/Caveman2Cosmos --slice 781`.
- Note: the check script can't read `OC4_MP_FRAME` through `os.environ`. Python copies the
  environment at start, and the engine sets the variable later with `_putenv_s`. Go by
  `CyGame().getTurnSlice()` instead (slice = frame + 1). Also, edit the script only before the
  run starts: the two sides read it at slightly different times.

| run | result |
|---|---|
| 1 (windows on) | Joined (880 KB save), frame 0 checksum equal. Joiner froze, then was killed (137). |
| 2 (offscreen) | Same freeze: joiner stuck at frame 0, host waiting for it. Cause found, see 5. |
| 3 (with the fix) | **In sync**: same checksums on both sides for frames 0 to 780 (27 checks, turn 0). Autoplay started on both at slice 781. Then **both crashed (SIGSEGV)** at the turn change, see 6. |
| single copy, not networked | Same start save, `--turns 2`: fine, 2 AI turns, no crash. |

## 5. Fixed in this branch: rendering hang

- Where: `src/render/MapWindow.cpp`.
- What: `groundToScreen()` and three similar lambdas (yield/unit icons, the path, `glideTo`)
  wrapped a point round a wrapping map with
  `while (abs(wx - camera.x) > size/2) wx += ±size;`.
- Why it hangs: for a point very far off the map (C2C seems to pass an invalid plot coordinate,
  around ±2^31 × plot size), adding one map width no longer changes the float. The loop never
  ends, and the main thread hangs in `render()`. In a network game that stops the frames, and the
  host waits forever.
- The fix: a `wrapNear()` helper with a single `std::remainder` step. It returns false (not on
  screen) for non-finite values or |w| > 1e7.
- Still to do: find **which** caller/coordinate is invalid in C2C (probably a viewport/invalid
  `getX()`). The fix isn't C2C-specific: any mod with invalid coordinates would hang.

## 6. Open: crash at the first turn change of a network game (both sides)

Backtrace (resolved with `atos`; base = crash address − 60 − nm offset of
`clearCanConstructCache`):

```
CvPlayer::clearCanConstructCache(BuildingTypes, bool) const + 60
CvPlayer::doTurn() + 476
CvPlayer::setTurnActive(bool, bool) + 5288
CvPlayer::setAlive(bool, bool) + 428
CvGame::update() + 1000
oc4::host::GameSession::update()
```

- The crash handler's own backtrace names only exported symbols. The macOS link (`nmedit -R`) made
  many functions local, so always re-resolve with `atos -o <dylib> -l <base>`.
- `clearCanConstructCache` writes `m_bCanConstructCached[i]`. That array is created only in
  `CvPlayer::reset(eID, false)` (CvPlayer.cpp ~1207), so it's most likely **NULL for the player
  concerned**.
- In C2C, `setAlive(false)` calls `setTurnActive(false)`, which ends the turn and calls
  `doTurn()`. So a player dying at the turn change is the likely path. `setAlive(true)` with
  simultaneous turns calls `setTurnActive(true)`.
- It doesn't crash single-player with the same save. The difference is the network setup:
  simultaneous turns, `GAME_MP_LOAD`, and seat statuses changed by `setupMultiplayer`.
- Players in the start save:
  - 0–5 are civs, alive, each with 1 unit and 0 cities.
  - 6–39 are empty (civ −1, never alive).
  - 40–43 and 49 are NPCs, alive.
  - 44–48 are NPCs, never alive.
  - 50 is never alive (civ 35, probably the barbarians).
- The new game's unused seats are `SS_CLOSED` (GameSession.cpp ~273). So `setupMultiplayer`'s
  OPEN→COMPUTER rule probably isn't the cause, unless `numSlots < MAX_PC_PLAYERS` left some seats
  at their default status: check this.

Next steps:
1. Reproduce in one process: host a network game for 1 human
   (`--load <start save> --host <port> --humans 1` plus the check script with slice ≥ 61). The
   last attempt failed only because macOS has no `timeout` command (exit 127): leave it out.
2. Run it under `lldb`: break on the crash, read `this` (x0) in `doTurn`/`setAlive`, and find the
   player id (compare with `gc.getPlayer(p)` pointers, or log from the check script each player's
   alive state at every check).
3. Then decide:
   - if a seat set to COMPUTER by `setupMultiplayer` gets activated: keep never-alive seats
     closed;
   - if it's C2C's simultaneous-turn path on a player without arrays: compare with what the
     original engine does on an MP load (does it call `reset` or `initInGame` for those players?).
4. Re-run the two-copy test for 15+ turns, and compare with `tools/mp_compare.py`.
5. Then gaps 1 and 2 (mod switch and fingerprint in the hello), and the Screens.cpp guard.

## 7. Forum and upstream (checked today)

- CivFanatics thread (to 24 Nov): MP status asked on 14 Nov, and bssth answered "will be done", no
  details.
  - Nimek ported C2C separately and reports saves compatible and the same AI decisions.
  - bssth says C2C's performance patches aren't usable directly for now.
  - The clean-room dispute is ongoing (keep to the clean-room rule).
- Upstream `bssth/openciv4` has no multiplayer or C2C PRs. The multiplayer work is only in the
  fork's stacked PRs #23–#29.
