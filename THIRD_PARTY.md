# Third-party software and data

Emoji Popup is MIT licensed (see `LICENSE`). It uses the following.

| What | Used for | License |
|---|---|---|
| [Qt 6](https://www.qt.io) (Core, Gui, Qml, Quick, Quick Controls, Network, DBus) | Interface and windowing. Linked dynamically and shipped as separate libraries, so you can swap in your own Qt build. Source: <https://download.qt.io/official_releases/qt/> | LGPL-3.0 |
| [emojilib](https://github.com/muan/emojilib) by Mu-An Chiou | Keywords for the built-in word list (`core/data/words.tsv`) | MIT |
| [Unicode CLDR](https://cldr.unicode.org) emoji annotations | Keywords for the built-in word list | Unicode License v3 |
| [ureq](https://github.com/algesten/ureq), [rustls](https://github.com/rustls/rustls), [ring](https://github.com/briansmith/ring) | Talking to the AI service over HTTPS | MIT / Apache-2.0 / ISC |
| [serde](https://serde.rs), serde_json | Settings and AI replies | MIT / Apache-2.0 |
| [keyring](https://github.com/hwchen/keyring-rs) | Keeps your API key in the system keychain | MIT / Apache-2.0 |
| [unicode-segmentation](https://github.com/unicode-rs/unicode-segmentation), [dirs](https://github.com/dirs-dev/dirs-rs) | Text handling, config folder | MIT / Apache-2.0 |
| Linux only: KWindowSystem, LayerShellQt (KDE), AT-SPI | Overlay window and reading the text box | LGPL-2.1+ |

The full list of Rust crates and their licenses: `cargo tree` or `cargo about` in `core/`.

Emoji images come from the emoji font already on your computer (Segoe UI Emoji, Apple Color Emoji or Noto Color Emoji). None are bundled.
