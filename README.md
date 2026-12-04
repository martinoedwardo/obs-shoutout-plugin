# OBS Shoutout Manager

An OBS Studio dock that runs Twitch shoutouts from chat. Type `!bso username`
in your chat and the plugin queues it, fires Twitch's official shoutout API,
and posts a confirmation back to chat — while respecting Twitch's cooldowns so
nothing gets silently dropped.

![Windows](https://img.shields.io/badge/platform-Windows%20x64-blue)
![OBS](https://img.shields.io/badge/OBS-30.0.0%2B-302E31)

---

## What it does

- **`!bso <username>` in chat** adds that streamer to a queue
- Fires the real Twitch **`/chat/shoutouts`** API (the same thing `/shoutout` does)
- Posts `!bso issued to @username - success` in chat when one goes through
- **Honours Twitch's cooldowns**: 2 minutes between any two shoutouts, 1 hour
  per streamer
- Someone on their 1-hour cooldown moves to the **back of the queue** instead of
  blocking everyone behind them, and is retried automatically
- Rate-limited shoutouts are re-queued and retried at exactly the time Twitch says
- Queue panel with **Remove Selected** and **Clear All**
- Activity log so you can see what happened and why

---

## Install

1. Download the latest
   **`obs-shoutout-manager-*-windows-x64.zip`** from the
   [Releases page](../../releases/latest)
2. Extract it anywhere (keep the folder structure)
3. **Close OBS completely**
4. Run **`install.bat`**
5. Start OBS and open **View → Docks → Shoutout Manager**

Requires **OBS Studio 30.0.0 or newer**, 64-bit Windows. No compiling, no
dependencies to install.

<details>
<summary>Installing by hand instead</summary>

Copy the `obs-shoutout-manager` folder into:

```
C:\ProgramData\obs-studio\plugins\
```

so that you end up with:

```
C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\bin\64bit\obs-shoutout-manager.dll
C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\data\locale\en-US.ini
```

Note this is `C:\ProgramData`, **not** `%APPDATA%\Roaming` — OBS does not scan
the Roaming folder for plugins on Windows.
</details>

---

## Set up your Twitch application

The plugin talks to Twitch as *you*, so it needs its own Twitch application.
This takes about two minutes and you only do it once.

1. Go to the [Twitch Developer Console](https://dev.twitch.tv/console/apps)
   and sign in
2. Click **Register Your Application**
3. Fill in:
   - **Name** — anything, e.g. `My Shoutout Bot`
   - **OAuth Redirect URLs** — exactly `http://localhost:21334/callback`
   - **Category** — Chat Bot
   - **Client Type** — Confidential
4. Click **Create**, then **Manage** on your new app
5. Copy the **Client ID**
6. Click **New Secret** and copy the **Client Secret**

> The redirect URL must match character for character, including the port and
> `/callback`, with no trailing slash. A mismatch gives you
> `redirect_mismatch` when you try to connect.

### Connect it

1. In OBS, open the **Shoutout Manager** dock
2. Paste the **Client ID** and **Client Secret**
3. Click **Connect Twitch Account**
4. Your browser opens — approve the permissions
5. The dock shows **Connected as yourname**

Credentials and your login are saved, so this is a one-time step. Nothing is
sent anywhere except Twitch.

**Permissions requested:** `moderator:manage:shoutouts` (send shoutouts),
`user:read:chat` (see `!bso`), `user:write:chat` (post the confirmation),
`user:bot` (act in chat).

---

## Using it

Type in your Twitch chat:

```
!bso somestreamer
```

The name appears in the queue and the shoutout fires when Twitch allows it.

### Things Twitch enforces, not the plugin

| Situation | What happens |
|---|---|
| **You are not live** | Twitch rejects shoutouts entirely. The activity log shows *"The broadcaster is not streaming live or does not have one or more viewers"* |
| **Within 2 min of the last shoutout** | Queued and sent automatically when the cooldown ends |
| **Same streamer within 1 hour** | Moved to the back of the queue, retried once eligible |
| **Someone used `/shoutout` manually** | That consumes the same 2-minute cooldown. The plugin waits exactly as long as Twitch says, then retries |

Using `/shoutout` yourself does **not** break the queue — the plugin just waits
its turn.

---

## Troubleshooting

The plugin logs everything it does. In OBS go to
**Help → Log Files → View Current Log** and search for `obs-shoutout-manager`.

| Symptom | Cause / fix |
|---|---|
| Dock not in **View → Docks** | Plugin not found. Confirm the DLL is at `C:\ProgramData\obs-studio\plugins\obs-shoutout-manager\bin\64bit\` and restart OBS |
| `compiled with newer libobs` in the log | Your OBS is older than 30.0.0 — update OBS |
| `redirect_mismatch` in the browser | The redirect URL on dev.twitch.tv is not exactly `http://localhost:21334/callback` |
| `No functional TLS backend was found` | Your OBS install is missing its Qt TLS plugin. Reinstall OBS |
| `Auth failed` / `HTTP 401` | Click **Disconnect**, then **Connect Twitch Account** again to re-authorise |
| `HTTP 400 ... not streaming live` | Expected — Twitch only allows shoutouts while you are live |
| Nothing happens on `!bso` | Check the log for `subscription active`. If it is missing, reconnect your account |

---

## Building from source

Most people do not need this — use the release ZIP. If you want to build it
yourself, see **[BUILDING.md](BUILDING.md)**.

Every push and tag is built automatically by
[GitHub Actions](../../actions), so release binaries always match the source.

---

## Privacy

Your Client ID, Client Secret and Twitch tokens are stored only on your own
machine, at:

```
%APPDATA%\obs-studio\plugin_config\obs-shoutout-manager\
```

The plugin talks to `id.twitch.tv`, `api.twitch.tv` and
`eventsub.wss.twitch.tv` and nothing else. There is no telemetry and no server
in the middle.

---

## License

[GPL-2.0](LICENSE), matching OBS Studio.
