# Building from source

Most people should just download the release ZIP — see [README.md](README.md).
This guide is for building it yourself.

## Overview

This plugin adds a dock to OBS that listens for `!bso <username>` in your
Twitch chat and fires the official Twitch `/chat/shoutouts` API, with a
2-minute global cooldown and 1-hour per-streamer cooldown enforced locally.

---

## Step 1: Install Prerequisites

You need four things installed before building. Do them in order.

### 1a. CMake

Download from https://cmake.org/download/ — choose the Windows x64 installer.

**Important:** During install, select **"Add CMake to the system PATH for all users"**.

Verify: open a new Command Prompt and run `cmake --version`. You should see a version number.

### 1b. Visual Studio Build Tools 2022

This provides the C++ compiler. You do **not** need the full Visual Studio IDE.

1. Go to https://visualstudio.microsoft.com/downloads/
2. Scroll down to **"Tools for Visual Studio"**
3. Download **"Build Tools for Visual Studio 2022"**
4. Run the installer
5. In the workloads screen, check **"Desktop development with C++"**
6. Click Install

This will take 5–10 minutes to download.

### 1c. Qt 6.7 (or newer)

1. Go to https://www.qt.io/download-qt-installer
2. Download the Qt Online Installer
3. Create a free Qt account if you don't have one
4. Run the installer, sign in
5. Choose **"Custom installation"**
6. Expand: Qt → Qt 6.7.x → check **"MSVC 2019 64-bit"**
7. Also check: **Qt → Qt 6.7.x → Additional Libraries → Qt WebSockets**
8. Install (takes a while — ~2GB)

Default install path is `C:\Qt`. If you install elsewhere, update `QT6_DIR`
in `build.bat`.

### 1d. OBS Studio Source

The plugin needs OBS headers and `.lib` files. Use the source tarball from
the same release page you already visited.

**File to download:** `OBS-Studio-32.1.2-Sources.tar.gz`

**Extracting** (it is two layers — a `.gz` wrapping a `.tar`):

1. Install **7-Zip** from https://www.7-zip.org/ if not already installed
2. Right-click `OBS-Studio-32.1.2-Sources.tar.gz` → 7-Zip → **Extract Here**
   — produces `OBS-Studio-32.1.2-Sources.tar`
3. Right-click that `.tar` → 7-Zip → **Extract Here**
   — produces a folder like `obs-studio-32.1.2`
4. Rename or move it to `C:\obs-source`
   so that `C:\obs-source\libobs\obs-module.h` exists

You do **not** need to build OBS manually — `build.bat` does it automatically
the first time (builds only `libobs` + `obs-frontend-api`, ~10 minutes).

---

## Step 2: Configure Your Twitch Application

1. Go to https://dev.twitch.tv/console
2. Click **Register Your Application**
3. Fill in:
   - **Name:** anything (e.g. "My Shoutout Bot")
   - **OAuth Redirect URLs:** `http://localhost:21334/callback`  
     *(This must be exact — no trailing slash)*
   - **Category:** Chat Bot
4. Click **Create**
5. Click **Manage** on your new app
6. Copy your **Client ID**
7. Click **New Secret**, copy the **Client Secret**

---

## Step 3: Credentials

Nothing to edit in the source. Client ID and Client Secret are entered in the
dock UI at runtime and saved to:

```
%APPDATA%\obs-studio\plugin_config\obs-shoutout-manager\settings.json
```

This means the compiled DLL is not tied to one Twitch application — you can
change credentials, or share the build, without recompiling.

---

## Step 4: Build

1. Open the **"Developer Command Prompt for VS 2022"**  
   (Search for it in the Start Menu — it sets up the MSVC environment)

2. Navigate to the plugin folder:
   ```
   cd C:\path\to\obs-shoutout-plugin
   ```

3. Run the build script:
   ```
   build.bat
   ```

4. The script will:
   - Configure with CMake
   - Compile the plugin
   - Copy `obs-shoutout-manager.dll` to `C:\Program Files\obs-studio\obs-plugins\64bit\`

If the install step fails with a permissions error, run the Developer Command
Prompt **as Administrator**, or manually copy the DLL:

```
copy build_x64\RelWithDebInfo\obs-shoutout-manager.dll
     "C:\Program Files\obs-studio\obs-plugins\64bit\"
```

---

## Step 5: Use the Plugin

1. Start OBS
2. Go to **Docks → Shoutout Manager** (top menu bar)
3. Enter your **Client ID** and **Client Secret**
4. Click **Connect Twitch Account**
5. Your browser opens — log in with your Twitch account and click **Authorize**
6. The dock shows "Connected as YourName"
7. Type `!bso somestreamer` in your chat — it will be queued and fired

### Cooldowns

- **2 minutes** between any two shoutouts (Twitch global limit)
- **1 hour** before the same streamer can be shouted out again
- If a shoutout is rate-limited (HTTP 429), it goes back to the front of the queue

### OBS Log

Every API call is logged to the OBS log file. If something isn't working:

1. In OBS: **Help → Log Files → View Current Log**
2. Search for `[obs-shoutout-manager]`
3. You'll see every HTTP request and response, including exact error codes

---

## Troubleshooting

| Error | Fix |
|-------|-----|
| `redirect_mismatch` | Check that `http://localhost:21334/callback` is registered exactly at dev.twitch.tv |
| `HTTP 401` on shoutout | Re-authenticate — token may have expired |
| `HTTP 403` on shoutout | Your account must be the broadcaster or a moderator of your own channel |
| `HTTP 429` on shoutout | Twitch cooldown not elapsed — plugin will retry automatically |
| `HTTP 400` on shoutout | Broadcaster or target user ID is wrong — check OBS log for the exact IDs being sent |
| Chat not receiving commands | Check EventSub subscription status in OBS log |
| Build error: `obs not found` | Make sure OBS was built first (Step 1d) |
| Build error: `Qt6 not found` | Check `QT6_DIR` in `build.bat` matches your Qt install path |

---

## File Structure

```
obs-shoutout-plugin/
├── CMakeLists.txt          — Build configuration
├── build.bat               — One-click build script
├── SETUP.md                — This file
└── src/
    ├── plugin-main.cpp     — OBS module entry point
    ├── plugin-support.h    — Logging macros
    ├── twitch-auth.cpp/hpp — OAuth PKCE flow, token management
    ├── twitch-api.cpp/hpp  — Helix API calls (shoutout, chat, user lookup)
    ├── queue-manager.cpp/hpp — Queue + cooldown logic
    ├── chat-listener.cpp/hpp — EventSub WebSocket, !bso command parsing
    └── shoutout-dock.cpp/hpp — OBS dock UI
```

---

## Building on macOS

Tested on Apple Silicon with OBS 32. You need OBS in `/Applications`, the Xcode
command line tools (`xcode-select --install`), CMake and Ninja
(`brew install cmake ninja`).

1. Download and extract the **OBS source** for the version of OBS you run, from
   the [OBS releases page](https://github.com/obsproject/obs-studio/releases).
   Only the headers are used; OBS itself is not built.
2. Open `buildspec.json` in that source and note the `prebuilt` and `qt6`
   versions. Download the matching `macos-deps-<version>-universal.tar.xz` and
   `macos-deps-qt6-<version>-universal.tar.xz` from the
   [obs-deps releases page](https://github.com/obsproject/obs-deps/releases)
   and extract each into its own folder.
3. Build:

   ```bash
   cmake -B build -G Ninja \
     -DCMAKE_BUILD_TYPE=RelWithDebInfo \
     -DOBS_SOURCE_DIR=/path/to/obs-studio \
     -DOBS_DEPS_DIR=/path/to/macos-deps \
     -DCMAKE_PREFIX_PATH=/path/to/macos-deps-qt6
   cmake --build build
   ```

4. Quit OBS and install:

   ```bash
   ditto build/obs-shoutout-manager.plugin \
     ~/Library/Application\ Support/obs-studio/plugins/obs-shoutout-manager.plugin
   ```

Settings and tokens are saved in
`~/Library/Application Support/obs-studio/plugin_config/obs-shoutout-manager/`.

**Why Qt has to match:** OBS for macOS ships no Qt TLS backend, so the build
copies `libqsecuretransportbackend.dylib` into the plugin bundle. That file uses
Qt's private API, so take it from the same Qt 6.x release OBS runs (the `Qt
Version` line in the OBS log). Pass `-DQT_TLS_PLUGIN=/path/to/the.dylib` to use
one from a different Qt install.

The build is signed ad hoc, which is fine on the Mac that built it. Sharing it
as a download would need Developer ID signing and notarization.

---

## Keeping the plugin working across OBS upgrades

You only need to build this **once**, against the oldest OBS version you want to
support. The resulting DLL keeps working on every newer OBS release.

### Why this works

OBS bakes a libobs version number into the plugin at compile time and checks it
at load:

| Plugin built against | Running OBS | Result |
|---|---|---|
| 32.1.2 | 32.0.2 | **Rejected** — "compiled with newer libobs" |
| 30.0.0 | 32.0.2 | Loads fine |
| 30.0.0 | 33.x, 34.x ... | Loads fine |

Newer OBS accepts older plugins. Older OBS rejects newer plugins. So build low,
run high.

### What to do

1. Download `OBS-Studio-30.0.0-Sources.tar.gz` from
   https://github.com/obsproject/obs-studio/releases/tag/30.0.0
2. Extract it to `C:\obs-source` (replacing what's there now)
3. Delete the plugin's `build_x64` folder and its `obs-sdk` folder
4. Run `build.bat` once

From then on, upgrade OBS whenever you like. Leave `C:\obs-source` pointing at
30.0.0 permanently — do not re-point it at newer sources.

**OBS itself is never built, and does not even need to be installed.**
`build.bat` only reads headers from `C:\obs-source`, and generates the two
import libraries it needs from the checked-in `tools\obs.def` and
`tools\obs-frontend-api.def`. That means no FFmpeg, no obs-deps download, no
10-minute compile — and the OBS source tree can be any version without needing
its dependencies present.

If you add a call to a new libobs or frontend function, add its name to the
matching `.def` file and delete `obs-sdk\` so it regenerates. A missing symbol
shows up as a clear linker error, not a runtime crash.

The generated files land in the plugin's `obs-sdk\` folder:

```
obs-sdk\lib\obs.lib
obs-sdk\lib\obs-frontend-api.lib
obs-sdk\include\obsconfig.h
```

Delete that folder if you ever want to regenerate them.

If you ever pick a minimum version, 30.0.0 is a good floor: it is when
`obs_frontend_add_dock_by_id()` (which this plugin uses) was introduced.

### The three compatibility constraints

**1. libobs version** — handled by the build-low-run-high rule above.

**2. Qt ABI** — Qt guarantees binary compatibility forward within Qt 6, so a
plugin built against Qt 6.8 runs against the Qt 6.9/6.10 that a future OBS
ships. Build against the Qt in the OBS deps folder of your *minimum* OBS
version, for the same reason as above. `QT6_DIR` in `build.bat` already points
inside `%OBS_SOURCE%\.deps\`, so it follows automatically when you swap the
source tree.

**3. Deprecated APIs** — the real long-term risk, since these get removed
outright. This plugin now avoids them:

| API | Status | What this plugin does |
|---|---|---|
| `obs_frontend_get_global_config()` | Deprecated, removal planned | Not used. Settings go in the plugin's own `settings.json` |
| `obs_frontend_add_dock()` | Deprecated | Not used — uses `obs_frontend_add_dock_by_id()` |
| `obs_module_get_config_path()` | Stable since OBS 21 | Used for tokens and settings |
| `blog()` / `util/base.h` | Stable | Used for all logging |

Everything else the plugin touches is the Twitch API over plain HTTPS, which is
entirely outside OBS and unaffected by OBS upgrades.

### After an OBS upgrade

Nothing to do. `build.bat` installs to the shared plugin folder that OBS scans
in addition to its own program directory:

```
C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\
    bin\64bit\obs-shoutout-manager.dll
    data\locale\en-US.ini
```

Note this is `C:\ProgramData`, **not** `%APPDATA%\Roaming`. OBS decides this
path in `AddExtraModulePaths()` in `obs-app.cpp`, which on Windows resolves
`CSIDL_COMMON_APPDATA`. A DLL placed in `%APPDATA%\obs-studio\plugins` will
never be found — OBS does not look there on Windows.

Both subfolders matter: without `bin\64bit` exactly, the DLL is not found, and
without `data\` OBS logs a locale warning on every start.

OBS updates never touch this folder, and writing there needs no Administrator
rights. Your tokens and credentials live under `%APPDATA%`, so those survive
upgrades too.

Delete any older copies so OBS cannot load a stale build:

```
del "C:\Program Files\obs-studio\obs-plugins\64bit\obs-shoutout-manager.dll"
rd /s /q "%APPDATA%\obs-studio\plugins\obs-shoutout-manager"
```

To go back to the system-wide location, edit `PLUGIN_DIR` near the top of
`build.bat`.

---

## Automated builds (GitHub Actions)

`.github/workflows/build.yml` builds the plugin on every push and pull request,
using exactly the same steps as `build.bat`:

1. Install Qt 6.5.3 (MSVC 2019 64-bit)
2. Sparse-clone the OBS 30.0.0 headers — `libobs` and `UI/obs-frontend-api` only
3. Generate the import libraries from `tools/*.def`
4. Configure and build with CMake
5. Package a ready-to-install ZIP

Nothing in CI needs OBS installed, which is why the `.def` approach matters.

### Cutting a release

Push a tag starting with `v`:

```bash
git tag v1.0.0
git push origin v1.0.0
```

The workflow builds it, creates a GitHub Release, and attaches
`obs-shoutout-manager-1.0.0-windows-x64.zip` containing:

```
obs-shoutout-manager/bin/64bit/obs-shoutout-manager.dll
obs-shoutout-manager/data/locale/en-US.ini
install.bat
uninstall.bat
README.md
LICENSE
```

The tag's version is compiled in and appears in the OBS log on load, so you can
always tell which build someone is running.

For non-tag pushes the ZIP is still produced, as a workflow artifact on the
[Actions tab](../../actions) — handy for testing before you tag.

### Changing the minimum OBS version

Edit `OBS_VERSION` at the top of the workflow, and `OBS_TARGET_VERSION` in
`build.bat`. Remember the rule: build against the **oldest** OBS you want to
support.
