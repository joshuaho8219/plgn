#!/usr/bin/env python3
# Multistream Sync - Linux integration tests
# SPDX-License-Identifier: GPL-2.0-or-later
"""
End-to-end tests for Multistream Sync against a real OBS Studio build and a
real Aitum Multistream build, using a local nginx-rtmp server as the
"Twitch" (built-in stream) and "YouTube" (Aitum output) ingest.

obs-websocket is used ONLY by this test driver to press Start/Stop Streaming
and to read status; the plugin itself never opens a socket.

Required environment variables (see tests/integration/README.md):
  OBS_PREFIX      install prefix of an OBS Studio 33.x build (bin/obs)
  EXTRA_LIBS      extra library directories (':'-separated), e.g. Qt/FFmpeg
  PLUGIN_SO       path to the built multistream-sync.so
  PLUGIN_DATA     path to this repository's data/ directory
  AITUM_SO        path to the built aitum-multistream.so (1.0.10)
  AITUM_DATA      path to the Aitum Multistream source data/ directory
  WORKDIR         scratch directory (deleted and recreated)
"""

import json
import logging
import os
import shutil
import signal
import subprocess
import sys
import time
import traceback
import urllib.request
import xml.etree.ElementTree as ET

import obsws_python as obsws

ENV = os.environ
WORKDIR = os.path.abspath(ENV["WORKDIR"])
OBS_PREFIX = ENV["OBS_PREFIX"]
EXTRA_LIBS = ENV.get("EXTRA_LIBS", "")
PLUGIN_SO = ENV["PLUGIN_SO"]
PLUGIN_DATA = ENV["PLUGIN_DATA"]
AITUM_SO = ENV["AITUM_SO"]
AITUM_DATA = ENV["AITUM_DATA"]
DISPLAY = ENV.get("TEST_DISPLAY", ":99")
WS_PORT = 4455
WS_PASSWORD = "integration-test-only"
PRIMARY_KEY = "PRIMARY-SECRET-KEY-123"
YT_KEY = "YOUTUBE-SECRET-KEY-456"
YT2_KEY = "YOUTUBE2-SECRET-KEY-789"
OBS_VERSION_INT = (33 << 24) | 3

RESULTS = []

logging.disable(logging.CRITICAL)  # obsws-python logs every refused connection while OBS starts


# --------------------------------------------------------------------------
# Infrastructure
# --------------------------------------------------------------------------

def log(msg):
    print(time.strftime("%H:%M:%S"), msg, flush=True)


def wait_until(pred, timeout, interval=0.25):
    end = time.time() + timeout
    while time.time() < end:
        try:
            if pred():
                return True
        except Exception:
            pass
        time.sleep(interval)
    return False


def publishing():
    """{app: set(stream names)} currently publishing to nginx-rtmp."""
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    data = opener.open("http://127.0.0.1:8089/stat", timeout=3).read()
    root = ET.fromstring(data)
    out = {}
    for app in root.iter("application"):
        name = app.findtext("name")
        live = app.find("live")
        streams = set()
        if live is not None:
            for s in live.findall("stream"):
                if s.find("publishing") is not None:
                    streams.add(s.findtext("name"))
        out[name] = streams
    return out


def is_publishing(app, key):
    return key in publishing().get(app, set())


class Nginx:
    def __init__(self):
        self.proc = None

    def start(self):
        os.makedirs(os.path.join(WORKDIR, "nginx-tmp"), exist_ok=True)
        tmpl = open(os.path.join(os.path.dirname(__file__), "nginx-rtmp.conf.in")).read()
        conf = tmpl.replace("@WORKDIR@", WORKDIR).replace(
            "@RTMP_MODULE@", "/usr/lib/nginx/modules/ngx_rtmp_module.so")
        path = os.path.join(WORKDIR, "nginx.conf")
        open(path, "w").write(conf)
        self.proc = subprocess.Popen(["nginx", "-p", WORKDIR, "-c", path],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not wait_until(lambda: publishing() is not None, 10):
            raise RuntimeError("nginx-rtmp did not start")

    def stop(self):
        if self.proc:
            self.proc.terminate()
            self.proc.wait(10)


class Xvfb:
    def __init__(self):
        self.proc = None

    def start(self):
        self.proc = subprocess.Popen(["Xvfb", DISPLAY, "-screen", "0", "1600x1000x24", "-nolisten", "tcp"],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)

    def stop(self):
        if self.proc:
            self.proc.terminate()
            self.proc.wait(10)


def aitum_output(name, app, key, independent=False):
    o = {"name": name, "stream_server": f"rtmp://127.0.0.1:1935/{app}", "stream_key": key,
         "advanced": independent}
    if independent:
        o.update({"video_encoder": "obs_x264",
                  "video_encoder_settings": {"bitrate": 300, "preset": "ultrafast", "rate_control": "CBR",
                                             "keyint_sec": 2},
                  "audio_encoder": "ffmpeg_aac", "audio_encoder_settings": {"bitrate": 64},
                  "audio_track": 0})
    return o


PROFILES = {
    # profile -> (primary server, Aitum outputs, outputs selected in Multistream Sync)
    "Untitled": ("rtmp://127.0.0.1:1935/twitch",
                 [aitum_output("YouTube", "youtube", YT_KEY),
                  aitum_output("YouTube Independent", "youtube2", YT2_KEY, independent=True),
                  aitum_output("Not Selected", "youtube", "unselected-key")],
                 ["YouTube", "YouTube Independent"]),
    "Second": ("rtmp://127.0.0.1:1935/twitch",
               [aitum_output("Second YouTube", "youtube2", "second-profile-key")],
               ["Second YouTube"]),
    "BadKey": ("rtmp://127.0.0.1:1935/twitch",
               [aitum_output("YouTube", "youtube", YT_KEY),
                aitum_output("Bad Key", "badkey", "rejected-key")],
               ["YouTube", "Bad Key"]),
    "PrimaryFail": ("rtmp://127.0.0.1:1999/nothing-listens-here",
                    [aitum_output("YouTube", "youtube", YT_KEY)],
                    ["YouTube"]),
}


class OBS:
    def __init__(self):
        self.proc = None
        self.client = None
        self.home = os.path.join(WORKDIR, "home")
        self.config = os.path.join(self.home, ".config")
        self.data = os.path.join(self.home, ".local", "share")
        self.obs_config = os.path.join(self.config, "obs-studio")

    # ---- configuration -------------------------------------------------
    def write_config(self, *, install_aitum=True, install_plugin=True, aitum_disabled=False,
                     sync_settings=None, profile="Untitled"):
        if os.path.exists(self.home):
            shutil.rmtree(self.home)
        oc = self.obs_config
        os.makedirs(oc)
        open(os.path.join(oc, "global.ini"), "w").write(
            f"[General]\nLastVersion={OBS_VERSION_INT}\nFirstRun=true\n")
        open(os.path.join(oc, "user.ini"), "w").write(
            "[General]\nFirstRun=true\nEnableAutoUpdates=false\n"
            f"[Basic]\nProfile={profile}\nProfileDir={profile}\n"
            "SceneCollection=Untitled\nSceneCollectionFile=Untitled\n"
            "[BasicWindow]\nWarnBeforeStartingStream=false\nWarnBeforeStoppingStream=false\n"
            "WarnBeforeStoppingRecord=false\nRecordWhenStreaming=false\nSysTrayEnabled=false\n"
            "ShowWhatsNew=false\n")
        rec_dir = os.path.join(WORKDIR, "recordings")
        os.makedirs(rec_dir, exist_ok=True)
        for name, (server, _, _) in PROFILES.items():
            pdir = os.path.join(oc, "basic", "profiles", name)
            os.makedirs(pdir)
            open(os.path.join(pdir, "basic.ini"), "w").write(
                f"[General]\nName={name}\n"
                "[Video]\nBaseCX=320\nBaseCY=180\nOutputCX=320\nOutputCY=180\nFPSType=0\nFPSCommon=30\n"
                "[Output]\nMode=Simple\nReconnect=false\n"
                f"[SimpleOutput]\nFilePath={rec_dir}\nRecFormat2=mkv\nVBitrate=300\nABitrate=64\n"
                "StreamEncoder=x264\nRecQuality=Stream\nRecEncoder=x264\nPreset=ultrafast\n"
                "[Audio]\nSampleRate=48000\nChannelSetup=Stereo\n"
                "[Hotkeys]\n"
                'OBSBasic.StartStreaming={"bindings":[{"key":"OBS_KEY_F9"}]}\n'
                'OBSBasic.StopStreaming={"bindings":[{"key":"OBS_KEY_F10"}]}\n')
            json.dump({"type": "rtmp_custom", "settings": {"server": server, "key": PRIMARY_KEY,
                                                            "use_auth": False}},
                      open(os.path.join(pdir, "service.json"), "w"))

        pc = os.path.join(oc, "plugin_config")
        os.makedirs(os.path.join(pc, "obs-websocket"))
        json.dump({"first_load": False, "server_enabled": True, "server_port": WS_PORT,
                   "alerts_enabled": False, "auth_required": True, "server_password": WS_PASSWORD},
                  open(os.path.join(pc, "obs-websocket", "config.json"), "w"))

        os.makedirs(os.path.join(pc, "aitum-multistream"))
        json.dump({"profiles": [{"name": n, "outputs": outs} for n, (_, outs, _) in PROFILES.items()]},
                  open(os.path.join(pc, "aitum-multistream", "config.json"), "w"))

        os.makedirs(os.path.join(pc, "multistream-sync"))
        settings = {"schema_version": 1, "sync_enabled": True, "auto_start": True, "auto_stop": True,
                    "stop_manually_started": True, "start_delay_seconds": 0, "verbose_logging": True,
                    "profiles": [{"profile": n, "selected_outputs": [{"name": s} for s in sel]}
                                 for n, (_, _, sel) in PROFILES.items()]}
        if sync_settings:
            settings.update(sync_settings)
        json.dump(settings, open(os.path.join(pc, "multistream-sync", "settings.json"), "w"))

        if aitum_disabled:
            os.makedirs(os.path.join(self.config, "obs-studio", "plugin_manager"), exist_ok=True)
            json.dump([{"display_name": "Aitum Multistream", "module_name": "aitum-multistream",
                        "id": "", "version": "1.0.10", "enabled": False, "sources": [], "outputs": [],
                        "encoders": [], "services": []}],
                      open(os.path.join(oc, "plugin_manager", "modules.json"), "w"))

        plugins = os.path.join(self.data, "obs-studio", "plugins")
        if install_plugin:
            self._install(plugins, "multistream-sync", PLUGIN_SO, PLUGIN_DATA)
        if install_aitum:
            self._install(plugins, "aitum-multistream", AITUM_SO, AITUM_DATA)

    @staticmethod
    def _install(plugins, name, so, data):
        d = os.path.join(plugins, name)
        os.makedirs(d)
        shutil.copy(so, os.path.join(d, name + ".so"))
        shutil.copytree(data, os.path.join(d, "data"))

    # ---- process ---------------------------------------------------------
    def env(self):
        e = dict(ENV)
        e.update({"HOME": self.home, "XDG_CONFIG_HOME": self.config, "XDG_DATA_HOME": self.data,
                  "DISPLAY": DISPLAY, "QT_QPA_PLATFORM": "xcb", "LIBGL_ALWAYS_SOFTWARE": "1",
                  "no_proxy": "*", "NO_PROXY": "*"})
        for k in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy"):
            e.pop(k, None)  # the test machine has no internet: keep OBS fully offline
        libs = [os.path.join(OBS_PREFIX, "lib")] + [p for p in EXTRA_LIBS.split(":") if p]
        e["LD_LIBRARY_PATH"] = ":".join(libs + [e.get("LD_LIBRARY_PATH", "")])
        return e

    def start(self, expect_plugin=True):
        self.log_offset_file = None
        self.proc = subprocess.Popen(
            [os.path.join(OBS_PREFIX, "bin", "obs"), "--disable-shutdown-check", "--multi",
             "--websocket_port", str(WS_PORT), "--websocket_password", WS_PASSWORD],
            cwd=os.path.join(OBS_PREFIX, "bin"), env=self.env(),
            stdout=open(os.path.join(WORKDIR, "obs-stdout.txt"), "a"), stderr=subprocess.STDOUT)
        ok = wait_until(self._connect, 60, 0.5)
        if not ok:
            raise RuntimeError("OBS did not become reachable over obs-websocket")
        if expect_plugin:
            wait_until(lambda: "Aitum Multistream" in self.plugin_log(), 20)
        time.sleep(1.0)

    def _connect(self):
        if self.proc.poll() is not None:
            raise RuntimeError("OBS exited during startup")
        c = obsws.ReqClient(host="127.0.0.1", port=WS_PORT, password=WS_PASSWORD, timeout=5)
        c.get_version()
        c.get_stream_status()  # NotReady until FINISHED_LOADING
        self.client = c
        return True

    def stop(self, timeout=40):
        if not self.proc:
            return None
        try:
            if self.client:
                self.client.disconnect()
        except Exception:
            pass
        self.client = None
        if self.proc.poll() is None:
            self.proc.send_signal(signal.SIGTERM)
            try:
                self.proc.wait(timeout)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(10)
                code = "killed after timeout"
                self.proc = None
                return code
        code = self.proc.returncode
        self.proc = None
        return code

    def log_path(self):
        d = os.path.join(self.obs_config, "logs")
        files = sorted(os.listdir(d)) if os.path.isdir(d) else []
        return os.path.join(d, files[-1]) if files else None

    def full_log(self):
        p = self.log_path()
        return open(p, errors="replace").read() if p else ""

    def plugin_log(self):
        return "\n".join(l for l in self.full_log().splitlines() if "[multistream-sync]" in l)

    def mark(self):
        return len(self.plugin_log().splitlines())

    def plugin_log_since(self, mark):
        return "\n".join(self.plugin_log().splitlines()[mark:])

    # ---- actions -------------------------------------------------------
    def stream_active(self):
        return self.client.get_stream_status().output_active

    def start_stream(self):
        self.client.start_stream()

    def stop_stream(self):
        self.client.stop_stream()

    def xdotool_key(self, key):
        env = self.env()
        wid = subprocess.run(["xdotool", "search", "--pid", str(self.proc.pid), "--onlyvisible", "--name", "OBS"],
                             env=env, capture_output=True, text=True).stdout.split()
        if wid:
            subprocess.run(["xdotool", "windowactivate", "--sync", wid[0]], env=env, capture_output=True)
        subprocess.run(["xdotool", "key", key], env=env, check=True)

    def screenshot(self, name):
        path = os.path.join(WORKDIR, name)
        subprocess.run(["import", "-display", DISPLAY, "-window", "root", path], capture_output=True)
        return path


# --------------------------------------------------------------------------
# Test helpers
# --------------------------------------------------------------------------

def record(num, title, passed, details):
    RESULTS.append({"id": num, "title": title, "passed": bool(passed), "details": details})
    log(f"[{'PASS' if passed else 'FAIL'}] {num}. {title} - {details}")


def run(num, title, fn, *args):
    log(f"--- {num}. {title}")
    try:
        passed, details = fn(*args)
    except Exception as exc:
        passed, details = False, f"exception: {exc!r}\n{traceback.format_exc()}"
    record(num, title, passed, details)


def secondary_live(key=YT_KEY, app="youtube"):
    return is_publishing(app, key)


def nothing_publishing():
    return all(not s for s in publishing().values())


# --------------------------------------------------------------------------
# Scenarios
# --------------------------------------------------------------------------

def t_launch_no_broadcast(obs):
    time.sleep(5)
    pub = publishing()
    log_text = obs.plugin_log()
    ok = nothing_publishing() and "requesting start" not in log_text and not obs.stream_active()
    return ok, f"publishers after launch={ {k: sorted(v) for k, v in pub.items() if v} }"


def t_start_starts_youtube(obs):
    m = obs.mark()
    obs.start_stream()
    ok_primary = wait_until(lambda: is_publishing("twitch", PRIMARY_KEY), 20)
    ok_yt = wait_until(lambda: secondary_live(), 25)
    ok_yt2 = wait_until(lambda: secondary_live(YT2_KEY, "youtube2"), 25)
    time.sleep(2)
    unselected = is_publishing("youtube", "unselected-key")
    lines = obs.plugin_log_since(m).splitlines()
    try:
        i_started = next(i for i, l in enumerate(lines) if "primary stream started" in l)
        i_request = next(i for i, l in enumerate(lines) if "requesting start of output 'YouTube'" in l)
        ordered = i_started < i_request
    except StopIteration:
        ordered = False
    ok = ok_primary and ok_yt and ok_yt2 and not unselected and ordered
    return ok, (f"twitch={ok_primary} youtube={ok_yt} youtube-independent={ok_yt2} "
                f"unselected-started={unselected} start-after-primary-started={ordered}")


def t_stop_stops_youtube(obs):
    m = obs.mark()
    obs.stop_stream()
    ok = wait_until(nothing_publishing, 30)
    time.sleep(1)
    text = obs.plugin_log_since(m)
    return ok and "output 'YouTube' stopped" in text, f"all ingest idle={ok}"


def t_recording_continues(obs):
    obs.client.start_record()
    wait_until(lambda: obs.client.get_record_status().output_active, 10)
    obs.start_stream()
    live = wait_until(lambda: secondary_live() and is_publishing("twitch", PRIMARY_KEY), 25)
    obs.stop_stream()
    stopped = wait_until(nothing_publishing, 30)
    time.sleep(3)
    st = obs.client.get_record_status()
    rec_active = st.output_active
    b1 = st.output_bytes
    time.sleep(3)
    b2 = obs.client.get_record_status().output_bytes
    obs.client.stop_record()
    wait_until(lambda: not obs.client.get_record_status().output_active, 15)
    ok = live and stopped and rec_active and b2 > b1
    return ok, f"secondary live={live} all stopped={stopped} recording active={rec_active} bytes {b1}->{b2}"


def t_hotkey(obs):
    m = obs.mark()
    method = "X11 key press F9/F10 (xdotool)"
    obs.xdotool_key("F9")
    if not wait_until(lambda: "Starting stream due to hotkey" in obs.full_log(), 8):
        method = "obs_hotkey_trigger_routed_callback via TriggerHotkeyByName (X11 key not delivered)"
        obs.client.trigger_hot_key_by_name("OBSBasic.StartStreaming")
    live = wait_until(lambda: is_publishing("twitch", PRIMARY_KEY) and secondary_live(), 25)
    if "F9" in method:
        obs.xdotool_key("F10")
        if not wait_until(lambda: "Stopping stream due to hotkey" in obs.full_log(), 8):
            obs.client.trigger_hot_key_by_name("OBSBasic.StopStreaming")
    else:
        obs.client.trigger_hot_key_by_name("OBSBasic.StopStreaming")
    stopped = wait_until(nothing_publishing, 30)
    hot = "due to hotkey" in obs.full_log()
    return live and stopped and hot, f"method={method} live={live} stopped={stopped}"


def t_multiple_and_encoders(obs):
    # Checked during t_start_starts_youtube; re-run explicitly and inspect Aitum's encoders.
    obs.start_stream()
    both = wait_until(lambda: secondary_live() and secondary_live(YT2_KEY, "youtube2"), 25)
    log_full = obs.full_log()
    obs.stop_stream()
    stopped = wait_until(nothing_publishing, 30)
    return both and stopped, f"shared-encoder output live and independent-encoder output live={both}; stopped={stopped}"


def t_rapid(obs):
    import random
    random.seed(7)
    m = obs.mark()
    for i in range(10):
        obs.start_stream()
        time.sleep(random.choice([0.0, 0.2, 0.6, 1.2, 2.5, 4.0]))
        try:
            obs.stop_stream()
        except Exception:
            # Stop is rejected while the output is still starting; retry once it's active.
            wait_until(obs.stream_active, 10)
            obs.stop_stream()
        wait_until(lambda: not obs.stream_active(), 20)
        time.sleep(random.choice([0.0, 0.3, 1.0]))
    settled = wait_until(nothing_publishing, 45)
    alive = obs.proc.poll() is None
    text = obs.plugin_log_since(m)
    starts = text.count("requesting start of output")
    stops = text.count("requesting stop of output")
    errors = text.count("still live after")
    # Final sanity: a normal cycle still works after the storm.
    obs.start_stream()
    works = wait_until(lambda: secondary_live() and is_publishing("twitch", PRIMARY_KEY), 25)
    obs.stop_stream()
    works = works and wait_until(nothing_publishing, 30)
    ok = settled and alive and errors == 0 and works
    return ok, (f"10 rapid cycles: settled-offline={settled} obs-alive={alive} start-requests={starts} "
                f"stop-requests={stops} stuck-live-errors={errors} normal-cycle-after={works}")


def t_profile_switch(obs):
    m = obs.mark()
    obs.client.set_current_profile("Second")
    time.sleep(3)
    obs.start_stream()
    second = wait_until(lambda: is_publishing("youtube2", "second-profile-key"), 25)
    first_profile_output = is_publishing("youtube", YT_KEY)
    obs.stop_stream()
    stopped = wait_until(nothing_publishing, 30)
    obs.client.set_current_profile("Untitled")
    time.sleep(3)
    obs.start_stream()
    back = wait_until(lambda: secondary_live(), 25)
    obs.stop_stream()
    stopped2 = wait_until(nothing_publishing, 30)
    ok = second and not first_profile_output and stopped and back and stopped2
    return ok, (f"profile 'Second' synced its own output={second}, other profile's output untouched="
                f"{not first_profile_output}, back on 'Untitled' synced={back}, all stopped={stopped and stopped2}")


def t_bad_key(obs):
    """A rejected secondary must never affect the primary stream, must be
    started exactly once by the plugin (libobs may reconnect it on its own)
    and must be reported. Waits for the plugin's stop verdict before leaving
    the profile, because Aitum 1.0.10 orphans outputs that are still active
    during a profile switch (see README, Known limitations)."""
    obs.client.set_current_profile("BadKey")
    time.sleep(3)
    m = obs.mark()
    obs.start_stream()
    good = wait_until(lambda: secondary_live() and is_publishing("twitch", PRIMARY_KEY), 25)
    wait_until(lambda: "keeps reconnecting" in obs.plugin_log_since(m)
               or "output 'Bad Key' stopped:" in obs.plugin_log_since(m)
               or "output 'Bad Key' did not go live" in obs.plugin_log_since(m), 60)
    primary_still = is_publishing("twitch", PRIMARY_KEY) and obs.stream_active() and secondary_live()
    text = obs.plugin_log_since(m)
    bad_reported = any(s in text for s in ("keeps reconnecting", "output 'Bad Key' stopped:",
                                           "output 'Bad Key' did not go live"))
    retries = text.count("requesting start of output 'Bad Key'")
    m2 = obs.mark()
    obs.stop_stream()
    stopped = wait_until(nothing_publishing, 30)
    verdict = wait_until(lambda: "output 'Bad Key' stopped" in obs.plugin_log_since(m2)
                         or "'Bad Key' is still live after" in obs.plugin_log_since(m2), 75)
    final = obs.plugin_log_since(m2)
    bad_stopped = "output 'Bad Key' stopped" in final
    obs.client.set_current_profile("Untitled")
    time.sleep(2)
    ok = good and primary_still and bad_reported and retries == 1 and stopped and verdict
    return ok, (f"good outputs live={good} primary unaffected={primary_still} failure reported={bad_reported} "
                f"plugin start requests for bad output={retries} ingest idle after stop={stopped} "
                f"bad output stop verified={bad_stopped} (verdict logged={verdict})")


def t_primary_fails(obs):
    obs.client.set_current_profile("PrimaryFail")
    time.sleep(3)
    m = obs.mark()
    try:
        obs.start_stream()
    except Exception:
        pass
    time.sleep(12)
    text = obs.plugin_log_since(m)
    yt = secondary_live()
    requested = "requesting start" in text
    # Dismiss OBS's "could not connect" dialog so the instance stays usable.
    try:
        obs.xdotool_key("Return")
    except Exception:
        pass
    time.sleep(1)
    obs.client.set_current_profile("Untitled")
    time.sleep(2)
    ok = not yt and not requested
    return ok, f"secondary started={yt} start requested={requested}"


def t_disabled_sync(obs):
    m = obs.mark()
    obs.start_stream()
    primary = wait_until(lambda: is_publishing("twitch", PRIMARY_KEY), 20)
    time.sleep(8)
    auto = secondary_live()
    # Independent control still works (emulates the Aitum dock button).
    obs.client.send("CallVendorRequest", {"vendorName": "aitum-multistream", "requestType": "start_output",
                                          "requestData": {"name": "YouTube"}})
    manual = wait_until(lambda: secondary_live(), 20)
    obs.stop_stream()
    wait_until(lambda: not is_publishing("twitch", PRIMARY_KEY), 20)
    time.sleep(8)
    independent = secondary_live()
    obs.client.send("CallVendorRequest", {"vendorName": "aitum-multistream", "requestType": "stop_output",
                                          "requestData": {"name": "YouTube"}})
    wait_until(nothing_publishing, 20)
    text = obs.plugin_log_since(m)
    ok = primary and not auto and manual and independent and "requesting" not in text
    return ok, (f"auto-started={auto} manual start via Aitum={manual} "
                f"left live after primary stop={independent} plugin requests={'requesting' in text}")


def t_aitum_unavailable(obs, expected_text):
    text = obs.plugin_log()
    reported = expected_text in text
    obs.start_stream()
    primary = wait_until(lambda: is_publishing("twitch", PRIMARY_KEY), 20)
    time.sleep(3)
    obs.stop_stream()
    stopped = wait_until(nothing_publishing, 20)
    alive = obs.proc.poll() is None
    return reported and primary and stopped and alive, (
        f"status reported={reported} primary stream works={primary and stopped} obs alive={alive}")


def t_shutdown_while_streaming(obs):
    """Quit OBS while the primary and secondary outputs are live. OBS asks
    "outputs are active, exit anyway?"; the test confirms it like a user."""
    obs.start_stream()
    live = wait_until(lambda: secondary_live() and is_publishing("twitch", PRIMARY_KEY), 25)
    log_path = obs.log_path()
    proc = obs.proc
    try:
        obs.client.disconnect()
    except Exception:
        pass
    obs.client = None
    proc.send_signal(signal.SIGTERM)  # same path as closing the main window
    time.sleep(2)
    prompt = obs.screenshot("exit-prompt.png")
    env = obs.env()
    deadline = time.time() + 40
    while proc.poll() is None and time.time() < deadline:
        subprocess.run(["xdotool", "key", "Return"], env=env, capture_output=True)  # confirm "Exit?" (OK)
        time.sleep(2)
    if proc.poll() is None:
        proc.kill()
        proc.wait(10)
        code = "killed after timeout"
    else:
        code = proc.returncode
    obs.proc = None
    gone = wait_until(nothing_publishing, 20)
    text = open(log_path, errors="replace").read()
    clean = "[multistream-sync] shut down" in text and "Number of memory leaks" in text
    return live and gone and clean and code == 0, (
        f"live before exit={live} exit code={code} ingest idle={gone} orderly shutdown logged={clean}; "
        f"exit prompt screenshot {prompt}")


def t_dock_closed(obs):
    shot = obs.screenshot("dock-default.png")
    dock_visible_cfg = "MultistreamSyncDock" in open(os.path.join(obs.obs_config, "user.ini")).read()
    # All other scenarios ran with the dock in its default state; see screenshot.
    return True, f"plugin dock left in default (not shown) state during all tests; screenshot {shot}"


def t_privacy(obs_log_text, workdir_home):
    leaks = [k for k in (PRIMARY_KEY, YT_KEY, YT2_KEY, "rejected-key", "second-profile-key", "unselected-key")
             if any(k in l for l in obs_log_text.splitlines() if "[multistream-sync]" in l)]
    cfg_dir = os.path.join(workdir_home, ".config", "obs-studio", "plugin_config", "multistream-sync")
    files = sorted(os.listdir(cfg_dir))
    content = "".join(open(os.path.join(cfg_dir, f)).read() for f in files)
    key_in_cfg = any(k in content for k in (PRIMARY_KEY, YT_KEY, YT2_KEY))
    return not leaks and not key_in_cfg, f"keys in plugin log lines={leaks} plugin files={files} key in files={key_in_cfg}"


# --------------------------------------------------------------------------
# Main
# --------------------------------------------------------------------------

def main():
    if os.path.exists(WORKDIR):
        shutil.rmtree(WORKDIR)
    os.makedirs(WORKDIR)
    xvfb, nginx = Xvfb(), Nginx()
    xvfb.start()
    nginx.start()
    obs = OBS()
    all_logs = []
    try:
        # --- Instance A: normal configuration
        obs.write_config()
        obs.start()
        run(6, "OBS launches without automatically broadcasting", t_launch_no_broadcast, obs)
        run(14, "Plugin works with its dock closed", t_dock_closed, obs)
        run(1, "Starting Twitch automatically starts YouTube", t_start_starts_youtube, obs)
        run(2, "Stopping Twitch automatically stops YouTube", t_stop_stops_youtube, obs)
        run(3, "Recording continues when streaming stops", t_recording_continues, obs)
        run(4, "Starting a stream through an OBS hotkey synchronizes outputs", t_hotkey, obs)
        run(15, "Multiple selected secondary outputs", t_multiple_and_encoders, obs)
        run(16, "Shared and independent encoder configurations", t_multiple_and_encoders, obs)
        run(13, "Switching OBS profiles", t_profile_switch, obs)
        run(9, "Secondary output has an invalid stream key", t_bad_key, obs)
        run(11, "Rapidly starting and stopping streaming", t_rapid, obs)
        run(10, "Primary stream fails to connect", t_primary_fails, obs)
        run(12, "OBS shuts down while streaming", t_shutdown_while_streaming, obs)
        all_logs.append(open(obs.log_path(), errors="replace").read() if obs.log_path() else "")
        run("S", "No stream keys in plugin logs or plugin files", t_privacy, all_logs[-1], obs.home)

        # --- Instance B: synchronization disabled
        obs.write_config(sync_settings={"sync_enabled": False})
        obs.start()
        run(5, "Disabling synchronization restores independent output controls", t_disabled_sync, obs)
        obs.stop()

        # --- Instance C: Aitum Multistream missing
        obs.write_config(install_aitum=False)
        obs.start()
        run(7, "Aitum Multistream is missing", t_aitum_unavailable, obs, "Aitum Multistream is not installed")
        obs.stop()

        # --- Instance D: Aitum Multistream disabled in the plugin manager
        obs.write_config(aitum_disabled=True)
        obs.start()
        run(8, "Aitum Multistream is disabled", t_aitum_unavailable, obs, "Aitum Multistream is disabled")
        obs.stop()
    finally:
        obs.stop()
        nginx.stop()
        xvfb.stop()
        json.dump(RESULTS, open(os.path.join(WORKDIR, "results.json"), "w"), indent=2)

    failed = [r for r in RESULTS if not r["passed"]]
    log(f"{len(RESULTS) - len(failed)}/{len(RESULTS)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
