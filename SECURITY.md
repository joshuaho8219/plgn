# Security policy

## Scope and guarantees

Multistream Sync is a small native OBS Studio plugin. By design it:

- makes **no network requests** of any kind and opens **no sockets**;
- has **no telemetry, analytics, advertising, update checks or downloads**;
- starts **no processes or services** and creates no scheduled tasks;
- reads **no stream keys**, server URLs, account credentials or Aitum
  configuration files, and never logs them;
- writes exactly one file (plus OBS's automatic `.bak` copy):
  `%APPDATA%\obs-studio\plugin_config\multistream-sync\settings.json`,
  containing only on/off preferences, a start delay, profile names and the
  *names* of the Aitum outputs you ticked;
- talks to Aitum Multistream only through Aitum's documented vendor requests
  (`version`, `get_outputs`, `start_output`, `stop_output`), delivered
  in-process by obs-websocket's plugin API. The obs-websocket **server** does
  not need to be enabled and is never used by this plugin;
- reads output status through libobs (`obs_get_output_by_name`,
  `obs_output_active`, output signals) - read-only, never output settings.

See the *Data access* and *Security model* sections of the
[README](README.md) for details.

## Reporting a vulnerability

Please open a **private security advisory** on the GitHub repository
(Security → Advisories → *Report a vulnerability*) instead of a public issue.
Include the plugin version, OBS version and steps to reproduce. Never include
stream keys or account details in a report; they are not needed.

## Verifying a download

Every release file (installer EXE, ZIP, DLL) is built by the public GitHub
Actions workflow in `.github/workflows/build.yaml` from the tagged source,
and the workflow publishes `SHA256SUMS.txt`. Verify before installing:

```powershell
Get-FileHash .\multistream-sync-<version>-windows-x64-setup.exe -Algorithm SHA256
```

The installer is not code-signed, so Windows SmartScreen may warn about it.
It is built with Inno Setup from `installer/multistream-sync.iss`. It copies
the plugin files into `%ProgramData%\obs-studio\plugins\multistream-sync`
and registers one uninstall entry (Windows Settings → Apps), and does nothing
else.

or let `scripts/install-windows.ps1 -Sha256 <hash>` check it for you.
