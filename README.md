<p align="center">
  <img src="docs/logo.png" width="112" alt="Teletouche logo">
</p>

<h1 align="center">Teletouche</h1>

<p align="center">
  <b>Your laptop's fingerprint sensor, turned into ten shortcut keys.</b><br>
  Touch with your index finger to open YouTube, your thumb to open Notion, your little finger for WhatsApp.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4?logo=windows&logoColor=white" alt="Windows 10 and 11">
  <img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white" alt="C++17">
  <img src="https://img.shields.io/badge/UI-Dear%20ImGui-3FB27F" alt="Dear ImGui">
  <img src="https://img.shields.io/badge/license-MIT-lightgrey" alt="MIT license">
</p>

<p align="center">
  <img src="docs/screenshot.png" width="820" alt="Teletouche main window: both hands with linked fingers, the selected finger's action and settings">
</p>

Most laptop fingerprint sensors do one thing: unlock Windows. Teletouche gives each of your enrolled fingers its own job while you're signed in. Touch the sensor with a finger and its action runs, whichever app you're in.

The name is French: *télé* means far, and *touche* means both a touch and a key on a keyboard. A touch that reaches far.

## Features

* **One action per finger.** Open a program, a website, a folder or an app link (`whatsapp:`, `ms-settings:bluetooth`), press a key combo, or press a media key.
* **Double touch.** Touch the same finger twice for a second action.
* **Sign in keeps working.** Teletouche only sees touches that Windows didn't ask for. The lock screen and Windows Hello prompts work exactly as before.
* **No biometric data.** Fingerprints stay in Windows' own database. Teletouche only stores which finger number maps to which action.
* **Portable.** One exe, no installer, no admin rights. It lives in the tray and can start with Windows.
* **Hand diagram.** Link fingers by clicking them on a picture of your hands and touching the sensor once. Test mode lights up whichever finger you just touched.

## How it works

```mermaid
flowchart LR
    A([You touch the sensor]) --> B{Did Windows ask<br>for a fingerprint?}
    B -->|Yes: lock screen,<br>Hello prompt| C[Windows handles it.<br>Teletouche sees nothing.]
    B -->|No| D[Windows matches the finger<br>and reports its number]
    D --> E{Teletouche checks:<br>your account? unlocked?<br>linked finger?}
    E -->|Yes| F([Runs that finger's action])
    E -->|No| G[Ignored and logged]
```

Windows keeps every fingerprint in its system database, the one Windows Hello uses. When you touch the sensor and nothing has asked for a fingerprint, Windows matches the touch itself and tells listening apps which enrolled finger it was. Windows calls that number the *SubFactor*.

Teletouche listens for exactly these touches through the standard Windows Biometric Framework. It checks the touch belongs to the signed in user, looks the number up in its config, and runs the action. Some drivers report numbers like `0xF5` instead of "right index", so you tell Teletouche once which finger is which by linking it.

## Requirements

* Windows 10 or 11 (x64) with a fingerprint sensor that already works for Windows Hello sign in
* At least one finger enrolled in Windows (Settings, Accounts, Sign in options, Fingerprint)
* To build it yourself: Visual Studio 2022 with the *Desktop development with C++* workload

## Getting started

```bat
git clone https://github.com/hafabdulla/teletouche.git
cd teletouche
build.bat
```

`build.bat` finds Visual Studio on its own, builds the Release version with CMake and Ninja, and runs the unit tests. The app ends up in `build\Release\Teletouche.exe`. Use `build.bat debug` for a Debug build.

The exe has the C++ runtime built in, so you can copy it to another PC and run it as it is.

## Using it

1. **Start** `Teletouche.exe`. A short welcome animation plays (click to skip), then you see your two hands.
2. **Link a finger.** Click it on the hand, press **Link this finger**, and touch the sensor with it. It turns green.
3. **Choose what it does** under *When touched*. Text boxes save when you click away from them, and **Run it now** tries the action straight away.
4. **Check it** with **Test**. The next touch lights up its finger in yellow and nothing runs.
5. **Close the window.** Teletouche keeps listening from the tray. Right click the tray icon to open it, pause it, read the log or exit.

**Adding a finger:** Teletouche never enrolls fingers itself. **Add a finger in Windows...** opens the Windows fingerprint setup. Any finger added there can also sign in to Windows. Come back, press **Refresh**, and link it.

**Removing a finger:** **Remove** only unlinks it from Teletouche. The fingerprint stays in Windows and still signs you in.

### Actions

| Action | What it does | Example |
|---|---|---|
| Open a program | Starts an exe, with optional arguments and start folder. `%VARS%` are expanded. | `wt.exe` |
| Open a website | Opens a web address in your default browser | `https://youtube.com` |
| Open a folder | Opens a folder in Explorer | `D:\projects` |
| Open an app link | Opens any URI. This is how you start Microsoft Store apps, which have no exe. | `whatsapp:`, `spotify:`, `ms-settings:bluetooth` |
| Press keys | Sends a key combo. Press **Record** and then the combo, or type it. | `ctrl+shift+t`, `win+d` |
| Media key | Presses a media key | `play_pause`, `next`, `prev`, `volume_up`, `volume_down`, `mute` |

Key names: `a` to `z`, `0` to `9`, `f1` to `f24`, `space`, `tab`, `enter`, `esc`, `backspace`, `home`, `end`, `pgup`, `pgdn`, `ins`, `del`, `up`, `down`, `left`, `right`, `plus`, with modifiers `ctrl`, `shift`, `alt` and `win`.

Some limits of key combos come from Windows itself. Keys can't reach apps running as administrator. `win+l` and `ctrl+alt+del` can't be sent by any app. Windows key combos also run while you record them, so type those by hand.

### Double touch

Open **When touched twice** under a finger and pick a second action. Touch that finger twice within 1.5 seconds to run it.

There is one trade off: Teletouche can't know a touch was single until that time has passed. So a finger *with* a double touch action runs its single action about 1.5 seconds late. Fingers without one still run instantly.

### Settings

| Setting | Default | |
|---|---|---|
| Run actions on touch | on | Off pauses Teletouche. Link and Test still work. |
| Show a notification on each touch | on | e.g. *Right thumb → Notion.exe*. Errors always show. |
| Start with Windows | off | Starts hidden in the tray. Writes one value under `HKCU\...\Run`. |
| Cooldown | 800 ms | The same finger won't fire twice within this time |
| Double touch | 1500 ms | How long to wait for a second touch (300 to 3000) |

## Configuration

Everything lives in `%APPDATA%\Teletouche\`: `config.json` for your fingers and settings, and `teletouche.log` with one line per touch.

```json
{
  "cooldown_ms": 800,
  "double_touch_ms": 1500,
  "notifications": true,
  "listening": true,
  "fingers": {
    "RH_INDEX":  { "subfactor": 245, "action": { "type": "url", "target": "https://youtube.com" } },
    "RH_LITTLE": { "subfactor": 248, "action": { "type": "uri", "target": "whatsapp:" },
                   "double_action": { "type": "media", "target": "play_pause" } }
  }
}
```

* Positions are `LH_` or `RH_` followed by `THUMB`, `INDEX`, `MIDDLE`, `RING` or `LITTLE`.
* Action types are `launch`, `url`, `folder`, `uri`, `keys`, `media` and `none`. `launch` also takes `args` and `workdir`.
* Broken entries (unknown position, duplicate finger, unusable number) are skipped and logged. A file that isn't valid JSON is renamed to `config.json.bad-<time>` and Teletouche starts fresh.
* The log rotates at 1 MB and keeps three files. Windows account IDs are only ever logged shortened.
* Command line options: `--tray` starts hidden, and `--data-dir <folder>` keeps config and log somewhere else.

## Privacy and safety

Fingerprint sign in matters more than any shortcut, so these rules are built into the code:

* Only the Windows system fingerprint pool is used. No private databases, no sensor or service configuration.
* Teletouche never adds, deletes or changes a fingerprint. The app calls no enrollment or delete function at all.
* Windows Hello, its PIN, the TPM and Hello policies are never touched.
* No admin rights. The only registry write is the *Start with Windows* value.
* Touches from another Windows account, touches while locked, and the touch that unlocked the PC are all ignored.
* If Windows answers with an access or policy error, Teletouche reports it and stops. It never looks for a way around it.

## Compatibility

Teletouche uses only the public Windows Biometric Framework, so it isn't tied to one laptop brand. What matters is how the fingerprint driver behaves.

| Laptop | Sensor | Enhanced Sign in Security | Result |
|---|---|---|---|
| HP, Windows 11 Pro 23H2 | Synaptics FS7605 (match on chip) | off | ✅ Works. Each finger reports its own number (`0xF5` to `0xF9`). |

Tried it on another laptop? Open an issue with your laptop model, sensor name (Device Manager, Biometric devices) and what happened, and it'll be added here.

Things that can differ between laptops:

* **Enhanced Sign in Security (ESS).** Many recent laptops (Secured-core and Copilot+ PCs) turn it on. ESS reserves the sensor for sign in, and apps probably receive no touches at all. There's no supported way around that.
* **Telling fingers apart.** Some drivers report the same number for every finger. Teletouche then can't tell your fingers apart.
* **Managed PCs.** Work or school policy can block apps from using biometrics.

## Troubleshooting

<details>
<summary><b>Nothing happens when I touch the sensor</b></summary>

* Check that fingerprint sign in works (lock the PC and unlock with a finger).
* Look in Services for *Windows Biometric Service*. *Stopped* is normal when idle, since Windows starts it on demand. Just look; don't change it.
* Close anything that has a fingerprint prompt open (Hello prompts, password managers). While a prompt waits, touches go to it.
* Read the status line in the window and the log. `ignored: not linked` means the finger isn't linked yet, and `ignored: paused` means Teletouche is paused.

</details>

<details>
<summary><b>A key combo does nothing</b></summary>

The window that has focus may be running as administrator, which Windows protects from simulated keys. Teletouche shows an error notification when Windows refuses the keys.

</details>

<details>
<summary><b>Fingerprint sign in ever misbehaves</b></summary>

Sign in with your PIN, then remove and add your fingers again in Settings, Accounts, Sign in options, Fingerprint. Teletouche never changes fingerprints, so it can't cause this, but that is the recovery path. Link the fingers again afterwards, since Windows may give them new numbers.

</details>

## Project layout

```
src/
  biometric.*   every Windows Biometric Framework call lives here
  dispatch.*    the rules that decide what a touch does (pure logic, unit tested)
  app.*         touch handling, double touch timing, lock and unlock
  actions.*     launching programs, links, key combos and media keys
  config.*      config.json loading, saving and validation
  ui.*          the Dear ImGui window, hand diagram and welcome animation
  tray.*        tray icon, menu and notifications
  main.cpp      window, DirectX 11 and the message loop
tests/          unit tests, no sensor needed (build.bat runs them)
tools/          read only test tools from the early research phases
third_party/    Dear ImGui and nlohmann/json, bundled
```

Everything compiles at warning level 4 with warnings treated as errors.

## Roadmap

* A compatibility check on first run that tells you straight away whether your sensor is supported
* A one finger mode for sensors that can't tell fingers apart
* Sharper rendering on high DPI screens
* An ARM64 build

## License

MIT, see [LICENSE](LICENSE). Bundled libraries keep their own MIT licenses, see [third_party](third_party/README.md).

Teletouche was called FingerKeys while it was being built. If an old `%APPDATA%\FingerKeys` folder exists, its settings are copied over the first time Teletouche starts.
