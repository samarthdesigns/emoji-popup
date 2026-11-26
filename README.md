<p align="center"><img src="packaging/emoji-popup.svg" width="112" alt=""></p>

<h1 align="center">Emoji Popup</h1>

<p align="center">Press one key in any text box and get three emojis that fit what you just wrote.</p>

<p align="center"><img src="docs/demo.gif" width="760" alt="Typing a Slack message, pressing the shortcut, and picking an emoji from the popup"></p>
<p align="center"><a href="docs/demo.mp4">Watch with sound (MP4)</a></p>

---

Type a message anywhere — chat, email, a doc — press the shortcut, and a small card pops up with three emoji picks. Press 1, 2 or 3 (or click) and the emoji lands at the end of your text. It's also left on your clipboard.

There are two shortcuts:

| Shortcut | What it does |
|---|---|
| **AI emojis** | Sends the last bit of your text to the AI you connect and returns three picks that match the tone. |
| **On this computer** | Never sends anything. Matches your last words against a built-in list of about 6,000 words and slang. |

Defaults: **F7** / **F6** on Windows and Linux, **⌃⌥J** / **⌃⌥P** on Mac. You can change them during setup.

## Install

Grab the file for your system from [Releases](../../releases).

### Windows 10 / 11
1. Download `EmojiPopup-…-windows-setup.exe` and run it. No admin rights needed.
2. The app isn't code-signed yet, so Windows may show "Windows protected your PC". Click **More info → Run anyway**.

### macOS 13 or later (Apple silicon and Intel)
1. Download `EmojiPopup-…-macos.dmg`, open it and drag **Emoji Popup** into Applications.
2. The app isn't notarized yet. The first time you open it macOS will block it. Go to **System Settings → Privacy & Security**, scroll down and click **Open Anyway**.
3. Setup asks for **Accessibility** access. It's needed to copy your text and paste the emoji.

### Linux (Fedora, KDE Plasma 6 on Wayland)
1. Download `emoji-popup-…x86_64.rpm` and install it: `sudo dnf install ./emoji-popup-*.rpm`
2. Open **Emoji Popup** from the app launcher.
3. The first time you use it, KDE asks to allow keyboard control. Click **Allow** once. It's remembered.
4. Optional, for a faster popup: `sudo usermod -aG input $USER`, then log out and back in. This lets the app see when you've let go of the shortcut keys.

Other desktops (GNOME, X11) aren't supported yet.

## First run

The first launch opens a short setup in the same card the emojis use:

1. **Shortcuts.** Click a key and press the combination you want. You'll be told if another app already uses it.
2. **Popup delay.** 0 s is right for a single key like F7. If your shortcut uses several keys, set it to about 1 s so the keys you're still holding don't mix into the text.
3. **AI.** Pick Gemini, Claude, OpenAI, OpenRouter or Ollama and paste your own API key. There's a link to get one. You can also choose **No AI** and use only the built-in word list.

To change anything later, open Emoji Popup again from the Start menu, Applications or the app launcher. That opens Settings.

## Privacy

- The AI shortcut sends up to the last 500 characters of the text box to the service *you* chose, using *your* key. Nothing goes anywhere else. There's no analytics.
- The local shortcut never sends anything.
- Your API key is stored in the system keychain (Windows Credential Manager, macOS Keychain, KDE Wallet / Secret Service). It isn't stored in a file.
- To read your text, the app selects all the text in the box and copies it, then puts your old clipboard back. Terminals are skipped. On Linux password fields are skipped; on Windows and macOS, apps already block copying from password fields.

## Status

The Linux version is the one I use every day. The Windows and Mac versions are new and haven't had much real-world use yet. If something breaks, please [open an issue](../../issues).

## Build from source

You need Qt 6.9 or later, CMake, Ninja and Rust.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

On Linux you also need `kf6-kwindowsystem-devel`, `layer-shell-qt-devel`, `at-spi2-core-devel` and `dbus-devel`. `.github/workflows/build.yml` shows the exact steps for each system.

How the code is laid out:

| Folder | Contents |
|---|---|
| `core/` | Rust: AI providers, the key store, usage history, the built-in word list |
| `ui/`, `app/qml/` | The emoji card, the setup card and Settings (Qt Quick) |
| `app/main.cpp` | The popup flow, shared by every system |
| `platform/<os>/` | Shortcuts, the overlay window, copying text and pasting the emoji on each system |

## Credits

Designed by Samarth Nayyar and built with AI coding help. Emoji keywords come from [emojilib](https://github.com/muan/emojilib) and [Unicode CLDR](https://cldr.unicode.org). See [THIRD_PARTY.md](THIRD_PARTY.md).

MIT License.
