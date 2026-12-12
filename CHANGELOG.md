# Changelog

## 1.0.1 - 2026-12-12

Installation only; the plugin's behaviour is unchanged from 1.0.0.

- New Windows installer (`multistream-sync-1.0.1-windows-x64-setup.exe`):
  one click installs to `%ProgramData%\obs-studio\plugins\multistream-sync`,
  waits for OBS to be closed, and adds an uninstall entry under
  Windows Settings → Apps.
- `install-windows.ps1` / `uninstall-windows.ps1`: ask for administrator
  rights themselves, find the ZIP automatically, and keep the window open so
  errors can be read.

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
