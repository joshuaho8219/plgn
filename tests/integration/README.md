# Integration tests (Linux harness)

These scripts run the **real** plugin inside a **real** OBS Studio 33.0.3
build together with a **real** Aitum Multistream 1.0.10 build. A local
nginx-rtmp server on `127.0.0.1` stands in for Twitch (OBS's built-in stream)
and YouTube (Aitum outputs). Nothing leaves the machine.

They run on Linux because that is where OBS can be driven headlessly (Xvfb).
The plugin code is identical on Windows, but **Windows behaviour and real
Twitch/YouTube ingest still need manual verification** - see
[`docs/TESTING.md`](../../docs/TESTING.md).

## What you need

| Item | Notes |
|------|-------|
| OBS Studio 33.0.3 built from source and installed to a prefix | needs FFmpeg ≥ 8, Qt ≥ 6.10 on Linux |
| Aitum Multistream 1.0.10 built from source (tag `1.0.10`) | `aitum-multistream.so` + its `data/` folder |
| This plugin built for Linux | `multistream-sync.so` |
| `nginx` with the RTMP module (`libnginx-mod-rtmp`) | ingest stand-in |
| `Xvfb`, `xdotool`, `xwd`/ImageMagick (screenshots) | |
| Python 3 with `obsws-python` | test driver only |

obs-websocket is used **only by the test driver** (to press Start/Stop
Streaming and read status, password `integration-test-only`, port 4455 on
localhost). The plugin itself never opens a socket.

## Environment variables

```
OBS_PREFIX   install prefix of the OBS build (contains bin/obs)
EXTRA_LIBS   extra library dirs, ':'-separated (e.g. Qt and FFmpeg lib dirs)
PLUGIN_SO    path to multistream-sync.so
PLUGIN_DATA  path to this repository's data/ directory
AITUM_SO     path to aitum-multistream.so
AITUM_DATA   path to Aitum's data/ directory
WORKDIR      scratch directory (deleted and recreated by each run)
```

The harness creates an isolated `HOME` inside `WORKDIR` with its own OBS
profiles (`Untitled`, `Second`, `BadKey`, `PrimaryFail`), Aitum outputs and
plugin settings, so it never touches a real OBS configuration. The stream keys
it uses are dummy strings; scenario **S** checks that none of them ever appears
in the plugin's log lines or files.

## Running

```bash
python3 tests/integration/run_tests.py
```

```bash
BENCH_WINDOW_SECONDS=60 BENCH_ROUNDS=2 python3 tests/integration/benchmark.py
```

`run_tests.py` prints one `[PASS]`/`[FAIL]` line per scenario and leaves OBS
logs and screenshots in `WORKDIR`. `benchmark.py` compares OBS with and
without the plugin (idle and while streaming) and writes
`WORKDIR/benchmark.json`.
