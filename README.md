# OBS Shoutout Manager

An OBS Studio dock that runs Twitch shoutouts from chat. Type `!bso username`
in your chat and the plugin queues it, fires Twitch's official shoutout API,
and posts a confirmation back to chat — while respecting Twitch's cooldowns so
nothing gets silently dropped.

![Windows](https://img.shields.io/badge/platform-Windows%20x64-blue)
![OBS](https://img.shields.io/badge/OBS-30.0.0%2B-302E31)

<img src="docs/screenshot.png" alt="The Shoutout Manager dock in OBS, connected to Twitch, showing the empty shoutout queue with Remove Selected and Clear All buttons, and an activity log reading 'Listening for !bso commands in chat'" width="300" align="right">

## What it does

- **`!bso <username>` in chat** adds that streamer to a queue — usable by you
  and your moderators only
- Fires the real Twitch **`/chat/shoutouts`** API (the same thing `/shoutout` does)
- Posts `!bso issued to @username - success` in chat when one goes through
- **Honours Twitch's cooldowns**: 2 minutes between any two shoutouts, 1 hour
  per streamer
- Someone on their 1-hour cooldown moves to the **back of the queue** instead of
  blocking everyone behind them, and is retried automatically
- Rate-limited shoutouts are re-queued and retried at exactly the time Twitch says
- Queue panel with **Remove Selected** and **Clear All**
- Activity log so you can see what happened and why

The screenshot shows the dock once it is connected and listening. Your
Twitch username appears after **Connected**, and the Client ID and Client
Secret boxes are greyed out while connected.

<br clear="right">

---

## Requirements

- **Windows 10 or 11, 64-bit**
- **OBS Studio 30.0.0 or newer** — check with **Help → About** in OBS
- **A Twitch account with a verified email and two-factor authentication
  turned on.** Twitch will not let you register an application without both.
  Turn on 2FA under
  [Twitch Settings → Security and Privacy](https://www.twitch.tv/settings/security).
- **You must be live** for shoutouts to send. This is a Twitch rule, not a
  plugin limitation.

No compiling, and nothing else to install.

---

## Install

1. Download the latest **`obs-shoutout-manager-*-windows-x64.zip`** from the
   [Releases page](../../releases/latest)
2. Extract it anywhere, keeping the folder structure
3. **Close OBS completely**
4. Double-click **`install.bat`**
5. Start OBS, then in the **top menu bar** open
   **Docks → Shoutout Manager**

The dock appears as a panel you can drag anywhere in the OBS window, like the
Scenes or Audio Mixer panels.

> **Windows warning?** Windows sometimes shows *"Windows protected your PC"*
> for scripts downloaded from the internet. Click **More info → Run anyway**.
> `install.bat` is a short plain-text script — right-click it and choose
> **Edit** to read exactly what it does before running it.

<details>
<summary>Installing by hand instead</summary>

Copy the `obs-shoutout-manager` folder from the ZIP into:

```
C:\ProgramData\obs-studio\plugins\
```

so that you end up with:

```
C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\bin\64bit\obs-shoutout-manager.dll
C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\data\locale\en-US.ini
```

This is `C:\ProgramData`, **not** `%APPDATA%\Roaming`. OBS does not look for
plugins in the Roaming folder on Windows. `ProgramData` is hidden by default:
paste the path into the File Explorer address bar to get there.
</details>

---

## Set up your Twitch application

The plugin talks to Twitch as *you*, so it needs its own Twitch application.
This takes about two minutes and you only do it once.

1. Go to the [Twitch Developer Console](https://dev.twitch.tv/console/apps)
   and log in with your Twitch account
2. Click **Register Your Application**
3. Fill in:
   - **Name** — anything unique, e.g. `yourname-shoutouts`
   - **OAuth Redirect URLs** — exactly `http://localhost:21334/callback`
   - **Category** — Chat Bot
   - **Client Type** (if asked) — Confidential
4. Click **Create**, then **Manage** on your new app
5. Copy the **Client ID**
6. Click **New Secret** and copy the **Client Secret**

> The redirect URL must match character for character, including `http`
> (not `https`), the port `21334` and `/callback`, with no trailing slash.
> A mismatch gives you `redirect_mismatch` when you try to connect.

Keep the Client Secret private — treat it like a password.

### Connect it

1. In OBS, open the **Shoutout Manager** dock
2. Paste the **Client ID** and **Client Secret**
3. Click **Connect Twitch Account**
4. Your browser opens on Twitch. **Log in with the account you stream on** —
   not a separate bot account — and click **Authorize**
5. The browser says you can close the tab. Back in OBS, the dock shows
   **Connected as yourname** and the activity log ends with
   **Listening for !bso commands in chat**, as in the screenshot

You only do this once. Your credentials and login are saved, and the plugin
reconnects and refreshes its access automatically each time OBS starts.

**Permissions requested:** `moderator:manage:shoutouts` (send shoutouts),
`user:read:chat` (see `!bso`), `user:write:chat` (post the confirmation),
`user:bot` (act in chat).

---

## Using it

While live, type in your Twitch chat:

```
!bso somestreamer
```

The name appears in the dock's queue, and the shoutout fires as soon as Twitch
allows it. `!bso @somestreamer` works too.

**Only you and your moderators can use `!bso`.** If anyone else types it,
nothing is queued and the activity log notes *"Ignored !bso from name"*, so you
can see who tried. VIPs and subscribers count as regular viewers here.

To take a name back out of the queue, select it and click **Remove Selected**,
or click **Clear All**.

To stop the plugin listening, click **Disconnect**. That also clears your saved
login, so you will need to click **Connect Twitch Account** again afterwards.

### Things Twitch enforces, not the plugin

| Situation | What happens |
|---|---|
| **You are not live** | Twitch rejects shoutouts entirely. The activity log shows *"The broadcaster is not streaming live or does not have one or more viewers"* |
| **Within 2 min of the last shoutout** | Queued, and sent automatically when the cooldown ends |
| **Same streamer within 1 hour** | Moved to the back of the queue, retried once eligible |
| **Someone used `/shoutout` manually** | That uses the same 2-minute cooldown. The plugin waits exactly as long as Twitch says, then retries |

Using `/shoutout` yourself does **not** break the queue — the plugin just waits
its turn.

---

## Updating

Download the newer ZIP, close OBS, and run its `install.bat`. It replaces the
old version in place. Your credentials and login are kept, so there is nothing
to set up again.

## Uninstalling

Close OBS and run **`uninstall.bat`** from the ZIP. It removes the plugin and
asks whether to also delete your saved credentials and login.

---

## Troubleshooting

The plugin logs everything it does. In OBS go to
**Help → Log Files → View Current Log** and search for `obs-shoutout-manager`.

| Symptom | Cause / fix |
|---|---|
| **Shoutout Manager** missing from the **Docks** menu | Plugin not found. Check the DLL is at `C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\bin\64bit\` and restart OBS |
| `compiled with newer libobs` in the log | Your OBS is older than 30.0.0 — update OBS |
| *"Twitch requires two-factor authentication"* when registering the app | Turn on 2FA in your [Twitch security settings](https://www.twitch.tv/settings/security), then try again |
| `redirect_mismatch` in the browser | The redirect URL on dev.twitch.tv is not exactly `http://localhost:21334/callback` |
| *"Enter Client ID and Client Secret first"* | One of the two boxes is empty |
| *"Could not start local callback server"* | Another program is using port 21334. Close it, or restart your PC, and try again |
| `No functional TLS backend was found` | Your OBS install is missing its Qt TLS plugin. Reinstall OBS |
| `Auth failed` / `HTTP 401` | Click **Disconnect**, then **Connect Twitch Account** again |
| `HTTP 400 ... not streaming live` | Expected — Twitch only allows shoutouts while you are live |
| Nothing happens on `!bso` | Check the activity log says *Listening for !bso commands in chat*. If not, click **Disconnect** and connect again. Make sure you connected the account you stream on |
| *"Ignored !bso from name"* in the activity log | That person is not you or one of your moderators. Make them a moderator with `/mod name` if they should be able to use it |

Still stuck? [Open an issue](../../issues) and include the
`obs-shoutout-manager` lines from your OBS log. Remove anything that looks like a
token or secret first.

---

## Privacy

Your Client ID, Client Secret and Twitch tokens are stored only on your own
machine, in plain text, at:

```
%APPDATA%\obs-studio\plugin_config\obs-shoutout-manager\
```

Don't share the files in that folder. The plugin talks to `id.twitch.tv`,
`api.twitch.tv` and `eventsub.wss.twitch.tv` and nothing else. There is no
telemetry and no server in the middle.

---

## Building from source

Most people do not need this — use the release ZIP. If you want to build it
yourself, see **[BUILDING.md](BUILDING.md)**.

There is no macOS download yet, but it can be built from source:
see [Building on macOS](BUILDING.md#building-on-macos).

Every push and tag is built automatically by
[GitHub Actions](../../actions), so release binaries always match the source.

---

## License

[GPL-2.0](LICENSE), matching OBS Studio.
