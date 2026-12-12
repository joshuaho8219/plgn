# Multistream Sync for OBS Studio

Multistream Sync is a small native OBS Studio plugin. It starts and stops your
[Aitum Multistream](https://github.com/Aitum/obs-aitum-multistream) outputs
together with OBS's built-in **Start Streaming** / **Stop Streaming**.

Example setup: OBS's built-in stream goes to Twitch and an Aitum output goes
to YouTube. You press **Start Streaming** (button, hotkey or anything else),
and YouTube starts once the Twitch stream is live and its encoder is running.
Press **Stop Streaming** and YouTube stops too. Recording, replay buffer and
the virtual camera keep running.

- Open source (GPL-2.0-or-later). No network access, telemetry, ads or update checks.
- Never reads, stores or logs stream keys or account credentials.
- Adds no encoders, canvases, rendering or polling loops. It sits idle until
  OBS reports a streaming event.
- Leaves the OBS interface unchanged. The optional dock is under
  **Docks → Multistream Sync**, and the plugin also works with the dock closed.

| | Tested with |
|---|---|
| OBS Studio | 33.0.3 (needs 32.0 or newer, which has the plugin folder layout used here) |
| Aitum Multistream | 1.0.10 |
| OS | Windows 10/11 x64 (release target). Linux was used for automated tests. |

---

## Contents

1. [Installation](#installation)
2. [Usage](#usage)
3. [Removal](#removal)
4. [Architecture](#architecture)
5. [Dependencies](#dependencies)
6. [Data access](#data-access)
7. [Security model](#security-model)
8. [Troubleshooting](#troubleshooting)
9. [Known limitations](#known-limitations)
10. [Building from source](#building-from-source)
11. [Testing](#testing)
12. [License](#license)

---

## Installation

### Option A: installer (recommended)

1. Close OBS.
2. From the [latest release](https://github.com/joshuaho8219/plgn/releases/latest)
   download **`multistream-sync-<version>-windows-x64-setup.exe`** and run it.
3. Click **Yes** on the Windows administrator prompt, then **Install**, then
   **Finish**.
4. Start OBS and open **Docks → Multistream Sync**.

The installer isn't code-signed (a code-signing certificate costs money), so
Windows SmartScreen may show *Windows protected your PC*. Click **More info**,
then **Run anyway**. To check the file first, compare its hash with the value
on the release page:
`Get-FileHash .\multistream-sync-<version>-windows-x64-setup.exe`.

**Antivirus warnings.** New, unsigned installers are sometimes flagged by
machine-learning heuristics. VirusTotal showed 4 of 69 engines flagging 1.0.1,
all with generic labels such as `Wacatac.B!ml` or `ML:Win32/Generic`. Always
compare the SHA-256 with the release page; a match means you have exactly the
file GitHub Actions built from the public source. If your antivirus blocks
it, use Option B (the ZIP contains only the DLL and text files) and report the
false positive to your antivirus vendor. For Microsoft Defender use
<https://www.microsoft.com/wdsi/filesubmission>.

If OBS is still open, the installer asks you to close it first. Running a
newer installer later upgrades the plugin in place.

### What gets installed

OBS Studio 32/33 load third-party plugins from one folder per plugin:

```
C:\ProgramData\obs-studio\plugins\multistream-sync\
├── multistream-sync.dll
├── LICENSE.txt
├── data\
│   ├── manifest.json
│   └── locale\en-US.ini
└── uninstall\          (installer only: the uninstaller)
```

That's the whole install. Nothing goes into `C:\Program Files\obs-studio`,
and the plugin doesn't use the deprecated `bin\64bit` layout.

The installer makes exactly one registry change: the uninstall entry for
*Multistream Sync for OBS Studio* under Windows Settings → Apps. Uninstalling
removes it. The installer doesn't change OBS settings, add shortcuts,
services or startup items, download anything, or touch Aitum Multistream.
The ZIP and the scripts below make no registry changes at all.

### Option B: manual, from the ZIP

1. Close OBS.
2. Download `multistream-sync-<version>-windows-x64.zip` from the release
   page. Optionally check
   `Get-FileHash .\multistream-sync-<version>-windows-x64.zip` against the
   release page.
3. Extract the ZIP. It contains a single folder named `multistream-sync`.
4. Copy that folder to `C:\ProgramData\obs-studio\plugins\` (create
   `plugins` if needed; Windows asks for administrator permission). The final
   path must be
   `C:\ProgramData\obs-studio\plugins\multistream-sync\multistream-sync.dll`.
5. Start OBS. **Tools → Plugin Manager** should list *Multistream Sync*, and
   the OBS log should contain `[multistream-sync] ... loaded`.

### Option C: install script, from the ZIP

Save [`install-windows.ps1`](https://github.com/joshuaho8219/plgn/raw/HEAD/scripts/install-windows.ps1)
in the same folder as the ZIP. Close OBS, right-click the script and choose
**Run with PowerShell**, then accept the administrator prompt. Double-clicking
a `.ps1` file only opens it in Notepad. The script finds the ZIP by itself,
refuses to run while OBS is open, and keeps its window open until you press
Enter. To verify the ZIP hash as well:

```powershell
powershell -ExecutionPolicy Bypass -File .\install-windows.ps1 -Sha256 <hash>
```

---

## Usage

1. In the **Aitum Multistream** dock, set up your outputs as usual (server,
   key, encoder). Multistream Sync never sees these settings.
2. Open **Docks → Multistream Sync**.
3. Tick the Aitum outputs that should follow the main stream. Ticks are saved
   separately for each OBS profile.
4. Start streaming any way you like: the Controls dock, a hotkey, a stream
   deck, obs-websocket or another plugin. The ticked outputs start after the
   main stream is live, and they stop when it stops.

You can close the dock afterwards. Synchronization keeps working.

### Dock controls

| Control | Meaning |
|---|---|
| **Synchronize with Start/Stop Streaming** | Master switch. When it's off, the plugin does nothing and Aitum outputs are controlled only from Aitum's dock. Turning it on **never** starts anything. |
| **Start selected outputs automatically** | Start ticked outputs after the main stream goes live. |
| **Stop selected outputs automatically** | Stop ticked outputs when the main stream stops. |
| Output list | One row per Aitum output in the current profile, with its status: Offline, Starting, Connecting, Live, Reconnecting, Stopping, Error, Not available. Hover over a row to see details. |
| **Refresh** | Re-reads the output list from Aitum and clears old errors. |
| **Settings…** | Extra start delay (0-30 s, on top of the encoder check), *Also stop selected outputs that were started manually* (on by default, so no secondary stream is left live), *Verbose logging*. |

### Exactly what happens

**Start**

1. OBS starts the built-in stream as usual. The plugin doesn't change how.
2. When OBS reports *streaming started*, the plugin confirms that the stream
   output and its video and audio encoders are active. It checks every 250 ms
   for at most 10 s.
3. It waits the optional extra delay.
4. It asks Aitum to start each ticked output that isn't already live. Each
   output is requested **once**: a failed output is marked *Error* and isn't
   retried in a loop. A failed secondary never stops the main stream.

**Stop**

1. As soon as OBS reports *stopping*, any secondary starts that are still
   pending are cancelled.
2. The plugin asks Aitum to stop every ticked output it started. With the
   default setting it also stops ticked outputs that you started by hand.
3. It checks that each output really stopped. If one is still live it asks
   once more, then reports *Error*.

Other outputs are never touched: recording, replay buffer, virtual camera and
unticked Aitum outputs. The plugin never starts the main stream itself,
including when OBS launches and when you turn sync on.

---

## Removal

### If you used the installer

Close OBS, then open Windows **Settings → Apps → Installed apps**, find
*Multistream Sync for OBS Studio* and choose **Uninstall**. This removes the
plugin folder and the uninstall entry.

### If you installed from the ZIP

Close OBS and delete `C:\ProgramData\obs-studio\plugins\multistream-sync`.
You can also right-click `scripts\uninstall-windows.ps1` and choose
**Run with PowerShell**.

### Settings

Your sync preferences are kept on removal, so a reinstall picks them up
again. To delete them too, delete
`%APPDATA%\obs-studio\plugin_config\multistream-sync`, or run
`powershell -ExecutionPolicy Bypass -File .\uninstall-windows.ps1 -RemoveSettings`.

After removal, OBS and Aitum Multistream work exactly as before. The plugin
never changed their settings, so there is nothing to restore. The empty
*Multistream Sync* dock entry disappears on the next OBS start.

---

## Architecture

```
            OBS frontend events (UI thread)
 STREAMING_STARTING/STARTED/STOPPING/STOPPED, PROFILE_*, FINISHED_LOADING, EXIT
                          │
                          ▼
 ┌──────────────── SyncController (UI thread, state machine) ────────────────┐
 │ session state: Offline → Starting → Connecting → Live ⇄ Reconnecting       │
 │                → Stopping → Offline   (Error = needs attention)            │
 │ per-output state + libobs output signals (start/stop/reconnect)            │
 │ generation counter cancels stale waits/starts when the primary stops       │
 └───────────┬───────────────────────────────────────────────▲───────────────┘
             │ start_output / stop_output jobs                │ results (queued)
             ▼                                                │
     RequestWorker (one short-lived thread, only while jobs are queued)
             │  obs_websocket_call_request("CallVendorRequest", …)  (in-process)
             ▼
     Aitum Multistream vendor "aitum-multistream"
```

| File | Responsibility |
|---|---|
| `src/plugin-main.cpp` | Module entry. Creates the controller and registers the dock. |
| `src/sync-controller.*` | State machine, frontend-event handling, encoder-ready wait, verification, profile handling, shutdown. |
| `src/aitum-client.*` | The only code that talks to Aitum: availability probing, `version`, `get_outputs`, `start_output`, `stop_output`, read-only status lookup of the output object. |
| `src/request-worker.*` | Serial job queue. Aitum's `start_output`/`stop_output` block until Aitum's UI thread has run, so they **must not** run on the OBS UI thread (that would deadlock). The thread exists only while jobs are queued. |
| `src/sync-settings.*` | Loads and saves the preferences file (bounded sizes, atomic `obs_data_save_json_safe`). |
| `src/sync-dock.*`, `src/settings-dialog.*` | Plain Qt widgets with no stylesheets, so they follow the active OBS theme (light or dark). |
| `src/state-names.*` | State names and non-sensitive stop-code text. |

Design notes:

- **Event-driven.** Nothing runs while idle. Timers run only during a start
  (encoder wait at most 10 s, optional delay) and during short verification
  after a request (at most 7 checks over about 30 s).
- **Hotkeys and other start methods.** The plugin reacts to OBS frontend
  events, not to button clicks, so every way of starting or stopping the
  stream is handled the same way.
- **No duplicates or loops.** A start is never re-issued while one is pending
  or the output is live. A start is never retried. A stop is retried once.
  Reconnect storms are reported as *Error* and never answered with
  stop/start. Events are queued, so a frontend callback never runs inside
  another one.
- **Thread safety.** All state lives on the UI thread. libobs signal callbacks
  and worker results are posted to the UI thread with
  `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` and checked against
  per-output operation tokens and the session generation, so stale results
  are ignored.
- **Shutdown.** On `OBS_FRONTEND_EVENT_EXIT` the plugin stops accepting jobs,
  waits briefly for an in-flight request, disconnects signals and saves its
  settings. It doesn't start or stop anything during shutdown. OBS and Aitum
  stop their own outputs.

### Why obs-websocket's in-process API?

Aitum Multistream 1.0.10 exposes control only as obs-websocket **vendor
requests**. The source was checked at tag `1.0.10`: `version`, `get_outputs`,
`start_output`, `stop_output`, plus a few others this plugin doesn't use.
obs-websocket ships a header-only plugin API (`obs-websocket-api.h`) that
calls these vendor requests **directly inside the OBS process** through a
libobs proc handler. No socket, server, port or password is involved, and the
obs-websocket server can stay **disabled**. This is the most direct interface
Aitum supports. There's no simulated clicking, no window automation, no
injection or hooking, and no change to Aitum's files.

Status display reads the libobs output object Aitum creates. The plugin only
calls `obs_output_active` and connects to the output's
`start`/`stop`/`reconnect` signals. It never reads the output's settings or
service (which hold the key).

---

## Dependencies

At runtime:

- OBS Studio ≥ 32 with the bundled **obs-websocket** plugin loaded. The
  server setting doesn't matter.
- Aitum Multistream 1.0.10 (other versions that keep the same four vendor
  requests should work).
- Qt 6 and libobs / obs-frontend-api, all supplied by OBS.

At build time:

- CMake ≥ 3.28, Visual Studio 2022 (Windows), the official
  [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate)
  build system (included).
- OBS 33.0.3 sources and pre-built deps/Qt, downloaded automatically and
  pinned by SHA-256 in `buildspec.json`.
- `third_party/obs-websocket/obs-websocket-api.h`: an unmodified copy of the
  official header from obs-websocket 5.7.6 (GPL-2.0).

No other libraries are used.

---

## Data access

| What | Access | Why |
|---|---|---|
| OBS frontend events | read | to know when streaming starts, stops and changes profile |
| Current profile **name** | read | output ticks are per profile |
| OBS stream output's active flag and its encoders' active flags | read | to start secondaries only once the encoder is ready |
| Aitum output **names** and *vertical* flag (`get_outputs`) | read | to list them in the dock |
| Aitum `start_output` / `stop_output` by name | call | the actual synchronization |
| Aitum's libobs output object: active flag and start/stop/reconnect signals | read | status display and verification |
| `%APPDATA%\obs-studio\plugin_config\multistream-sync\settings.json` | read/write | the plugin's own preferences |
| `data\locale\*.ini` in the plugin folder | read | UI strings |

The plugin **does not** access:

- stream keys, server URLs or service settings, whether OBS's or Aitum's;
- Aitum's `config.json`, which stores keys in plain text;
- OBS profile or scene files, `basic.ini`, `service.json`;
- Twitch, YouTube or any other account or credential;
- any network host, other process, the registry or files outside the two
  locations above.

Example `settings.json`:

```json
{
  "schema_version": 1,
  "sync_enabled": true,
  "auto_start": true,
  "auto_stop": true,
  "stop_manually_started": true,
  "start_delay_seconds": 0,
  "verbose_logging": false,
  "profiles": [
    { "profile": "Untitled", "selected_outputs": [ { "name": "YouTube" } ] }
  ]
}
```

Log lines (prefix `[multistream-sync]`) contain only output names, states and
OBS stop codes. They never contain keys, URLs or credentials. The automated
tests check this (scenario **S**).

---

## Security model

- **Least privilege.** The plugin uses only libobs, the OBS frontend API, Qt
  widgets and obs-websocket's in-process vendor-request call. It requests no
  elevated rights at runtime. Installing needs administrator rights only
  because OBS's machine-wide plugin folder is admin-writable. That same
  protection stops other users or malware from swapping the DLL without
  elevation.
- **No network.** The code contains no socket, HTTP, DNS or update code.
  (Aitum Multistream itself checks for updates on `api.aitum.tv`. That is
  Aitum's own behaviour and is unaffected by this plugin.)
- **No remote control surface.** Nothing is registered with obs-websocket.
  No vendor, request or event is added, so nothing new is reachable from the
  WebSocket server.
- **Input handling.** Data from Aitum (output names) is length-bounded and
  shown with `Qt::PlainText`, and `&` mnemonics are escaped. Settings are
  bounded (256 profiles, 64 outputs, 256-character names). Every log call uses
  a literal format string.
- **Failure containment.** Each Aitum call checks for success. A missing,
  disabled or incompatible Aitum results in a status message, never a crash.
  The main stream never depends on a secondary.
- **Supply chain.** The release DLL is built only by the public GitHub
  Actions workflow from pinned, hash-checked OBS sources. Release files come
  with SHA-256 checksums.

See also [SECURITY.md](SECURITY.md).

---

## Troubleshooting

Open **Help → Log Files → View Current Log** and search for `multistream-sync`.

| Symptom / dock message | Cause and fix |
|---|---|
| *Aitum Multistream is not installed.* | Install Aitum Multistream 1.0.10. |
| *Aitum Multistream is disabled in Tools → Plugin Manager.* | Enable it there and restart OBS. |
| *…did not load because Aitum Stream Suite is installed.* | Aitum Multistream refuses to load next to Aitum Stream Suite. Use one of them. |
| *The obs-websocket plugin (bundled with OBS) is not loaded.* | Re-enable obs-websocket in Plugin Manager. Its server can stay off. |
| *control interface was not found (unsupported version?)* | Aitum version without the vendor requests. Use 1.0.10. |
| Output shows **Error – did not go live** | Aitum couldn't start it: wrong server or key, network, encoder. Check Aitum's dock and the log. Fix it, then press **Refresh**. |
| Output shows **Error – keeps reconnecting** | The ingest accepts and then drops the connection, which usually means an invalid key. Fix the key in Aitum. The plugin doesn't restart it in a loop. |
| Output shows **Error – still live after stop requests** | Stop it in Aitum's dock. See the limitations below. |
| **Not available** next to an output | It's ticked but no longer exists in this profile. Untick it or recreate it in Aitum. |
| Aitum shows a confirmation dialog when outputs start or stop | Aitum's own *Warn before starting/stopping* setting. It appears only while Aitum's dock is visible. Answer it, or turn the warnings off in Aitum's settings. |
| Nothing happens at all | Check the master switch, *Start selected outputs automatically*, and that the outputs are ticked **in the current profile**. |
| The plugin doesn't load | The DLL must be at `C:\ProgramData\obs-studio\plugins\multistream-sync\multistream-sync.dll` and OBS must be 32 or newer. Look for "Failed to load" in the log. |

---

## Known limitations

- **Aitum 1.0.10 and profile switches.** If an Aitum output is still live when
  you switch OBS profiles, Aitum removes its button but keeps the output
  running. You can't stop it from Aitum's dock any more. When it later stops,
  Aitum touches the deleted button, and in testing OBS crashed once because of
  this. This is an Aitum bug and happens without this plugin too. OBS itself
  blocks profile switches while its own stream is live, but not while only
  Aitum outputs are live. The plugin logs a warning when this happens. Stop
  Aitum outputs before switching profiles.
- **Status mirrors Aitum's internal output name.** Per-output status comes
  from the libobs output Aitum creates (`aitum_multi_output_<name>`, or the
  vertical-canvas output). If a future Aitum renames it, control still works
  but the status shows *Unknown*.
- **No live push events from Aitum.** Aitum's own `output_started`/`stopped`
  events are delivered only to WebSocket clients, not to in-process callers.
  The plugin uses libobs output signals instead.
- **Stopping an output that is stuck connecting.** libobs can take a while to
  stop an output that is still waiting on an ingest. The plugin retries once,
  then reports it instead of looping.
- **Aitum confirmation dialogs** (see Troubleshooting) pause the start or stop
  until you answer them.
- **Aitum non-advanced outputs share the main encoder** and therefore need
  the main stream running. That is how Aitum works. The plugin's encoder check
  makes sure the encoder is active before it starts them.
- **Only Windows x64 is packaged.** The code is portable and was tested on
  Linux, but macOS hasn't been tested.

---

## Building from source

### Windows (local)

Requirements: Visual Studio 2022 with the *Desktop development with C++*
workload, CMake ≥ 3.28, PowerShell 7 or Windows PowerShell 5.1, and Git.

```powershell
git clone https://github.com/joshuaho8219/plgn.git
cd plgn
.\scripts\build-windows.ps1
```

The script configures with the `windows-x64` preset. The first build
downloads OBS 33.0.3 sources and OBS's pre-built dependencies, checked
against the SHA-256 values in `buildspec.json`. It then builds
`RelWithDebInfo` and writes these files to `release\`:

- `release\RelWithDebInfo\multistream-sync\…` (install layout)
- `release\multistream-sync-<version>-windows-x64.zip`
- `release\SHA256SUMS.txt`

To also build the installer EXE, install [Inno Setup 6](https://jrsoftware.org/isinfo.php)
and run:

```powershell
& "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" /DAppVersion=<version> "/DSourceDir=$PWD\release\RelWithDebInfo\multistream-sync" "/DOutputDir=$PWD\release" "/DRepoRoot=$PWD" installer\multistream-sync.iss
```

### Windows (GitHub Actions)

Every push runs `.github/workflows/build.yaml` on `windows-2022` with warnings
treated as errors. The run builds the installer with Inno Setup and uploads
the installer, the ZIP, the DLL, `SHA256SUMS.txt` and the PDB as artifacts, and prints the SHA-256 values in the run summary.

### Linux (for development and tests)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON -DCMAKE_PREFIX_PATH=<obs prefix>;<qt prefix>
```

```bash
ninja -C build
```

---

## Testing

See [docs/TESTING.md](docs/TESTING.md) for the scenario list, which scenarios
were run automatically against real OBS 33.0.3 and Aitum 1.0.10 builds, the
resource measurements, and the checklist for manual verification on Windows
with real Twitch and YouTube ingest.

---

## License

GPL-2.0-or-later (see [LICENSE](LICENSE)), the same as OBS Studio. This
project uses no code from other "sync" plugins.
