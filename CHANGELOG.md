# Changelog

## 1.0.0 - 2026-12-12

First version.

- Starts the selected Aitum Multistream outputs after OBS's built-in stream
  is live and its encoders are active; stops them when the built-in stream
  stops (also for hotkeys, the Controls dock, obs-websocket and other plugins).
- Optional "Multistream Sync" dock (Docks menu) with sync, auto-start and
  auto-stop switches, per-profile output selection and per-output status.
- Settings: optional extra start delay (0-30 s), stopping manually started
  outputs, verbose logging.
- Never starts streaming on its own; recording, replay buffer and virtual
  camera are never touched.
- Warns in the log when a profile switch happens while an Aitum output is
  still live (Aitum 1.0.10 loses control of such outputs).
- Windows x64 build for OBS Studio 32/33, installed to
  `%ProgramData%\obs-studio\plugins\multistream-sync\`.
