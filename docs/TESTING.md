# Testing

There are two kinds of testing here, and this document keeps them apart:

- **Executed:** automated tests that actually ran. They used real builds of
  OBS Studio 33.0.3 and Aitum Multistream 1.0.10 with the real plugin, on
  Linux (Xvfb, software rendering). A local nginx-rtmp server stood in for
  Twitch and YouTube. The harness is in [`tests/integration`](../tests/integration).
- **Manual:** checks that still need a person on Windows 11 with real Twitch
  and YouTube accounts. The automated runs can't cover these, so **don't
  treat the Windows build as verified until the checklist below is done.**

The Windows x64 DLL itself is built and compiled with warnings treated as
errors (MSVC `/WX`) by GitHub Actions on every push. It has not been
*run* on Windows by the automated tests.

## Automated results (final run, plugin 1.0.0, commit 4221aa4 + workflow-only change)

Result: **17 / 17 passed** (16 scenarios + privacy check).

| # | Scenario | Result | What was checked |
|---|---|---|---|
| 1 | Starting Twitch starts YouTube | PASS | Both selected Aitum outputs (shared and independent encoder) published to the local ingest. An unselected output stayed off. Secondary start came after the primary *started* event. |
| 2 | Stopping Twitch stops YouTube | PASS | All ingest streams went idle. |
| 3 | Recording continues | PASS | Recording stayed active and the file kept growing after streaming stopped. |
| 4 | Hotkey start/stop | PASS | Real X11 key presses (F9/F10 bound to OBS Start/Stop Streaming hotkeys). |
| 5 | Disabling sync restores independent control | PASS | Nothing was auto-started. An output started by hand in Aitum stayed live after the primary stopped. The plugin sent no requests. |
| 6 | No automatic broadcast at launch | PASS | No publishers after OBS start. |
| 7 | Aitum missing | PASS | Status message shown, primary stream works, OBS stable. |
| 8 | Aitum disabled (Plugin Manager) | PASS | Same as 7. |
| 9 | Invalid secondary key | PASS | Ingest rejects the key. The good output went live, the primary was unaffected, the failure was reported, there was exactly **1** start request (no retry loop), and the stop was verified. |
| 10 | Primary fails to connect | PASS | No secondary start was requested. |
| 11 | Rapid start/stop | PASS | 10 fast cycles. Settled offline with no stuck outputs, OBS alive, and a normal cycle worked afterwards. |
| 12 | Shutdown while streaming | PASS | OBS exit prompt confirmed. Exit code 0, ingest idle, orderly plugin shutdown logged. |
| 13 | Profile switching | PASS | Each profile synced its own selected output. The other profile's output was untouched. |
| 14 | Dock closed | PASS | All tests ran with the dock in its default hidden state. |
| 15 | Multiple outputs | PASS | Two outputs started and stopped together. |
| 16 | Shared and independent encoders | PASS | Both Aitum modes went live and stopped. |
| S | Privacy | PASS | No test stream key appears in plugin log lines or in the plugin's files (`settings.json`, `settings.json.bak`). |

Earlier runs found three issues, all now fixed:

- A reconnect loop on rejected keys wasn't reported.
- A test didn't handle OBS's exit confirmation.
- An OBS crash was traced to an **Aitum 1.0.10 bug** with outputs left live
  across a profile switch. This one is now documented and warned about; see
  the README's *Known limitations*.

## Resource usage (measured)

`tests/integration/benchmark.py` measured the whole OBS process with and
without the plugin under the same workload. It ran 60 s windows, 2 rounds
per variant, in alternating order.

| Phase | Metric | Without plugin | With plugin | Difference |
|---|---|---|---|---|
| Idle | CPU % (one core = 100) | 21.44 | 21.31 | −0.13 (noise) |
| Idle | RSS | 214.42 MB | 214.90 MB | **+0.48 MB** |
| Idle | Threads | 22 | 22 | 0 |
| Streaming (primary + 1 Aitum output) | CPU % | 28.59 | 26.28 | −2.3 (noise) |
| Streaming | RSS | 234.85 MB | 235.28 MB | **+0.43 MB** |
| Streaming | Threads | 37.5 | 37.0 | 0 |

How to read these numbers:

- Memory is about **0.5 MB**, which is under the 5 MB target.
- The plugin adds no permanent threads. Its worker thread exists only while
  a start/stop request is in flight.
- The CPU difference is smaller than the noise between runs (individual
  idle runs ranged from 20.2 % to 22.4 %), so **no measurable CPU cost** was
  found. The high baseline comes from OBS's software rendering under Xvfb,
  not from the plugin. Absolute numbers on Windows with a GPU will be lower,
  but the plugin's share should be the same: it has no idle work at all.

## Manual verification checklist (Windows 11, OBS 33.0.3, Aitum 1.0.10)

These need a real machine and accounts. Nothing below has been run yet.

1. Install with `scripts\install-windows.ps1 -Sha256 …`. Check that **Tools →
   Plugin Manager** lists Multistream Sync and the log shows
   `[multistream-sync] loaded`.
2. Check the OBS UI is unchanged. **Docks → Multistream Sync** should open a
   dock that matches the theme (try both the dark and light themes).
3. Twitch (built-in) + YouTube (Aitum, shared encoder): run scenarios 1-4,
   then 9-13 and 15-16, against the real ingest. Watch YouTube Studio's
   stream health, and check that YouTube starts only after Twitch is live.
4. Repeat with recording running, and again with the replay buffer and the
   virtual camera on.
5. Enable Aitum's *Warn before starting/stopping* with its dock visible.
   Confirm its dialogs appear and that answering them completes the action.
6. Disable Aitum in Plugin Manager, restart OBS, and confirm the status
   message appears and Twitch works (scenario 8). Remove Aitum (scenario 7).
7. Quit OBS while streaming (scenario 12). Check that YouTube Studio shows
   the stream ended and that OBS restarts cleanly.
8. Uninstall with `scripts\uninstall-windows.ps1`. Check that OBS and Aitum
   still work and the dock entry is gone.

Please report the results, especially any differences from the automated
results, in a GitHub issue. Leave out stream keys.
