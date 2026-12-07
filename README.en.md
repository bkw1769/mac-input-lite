# mac-input-lite

**Draw a circle while dragging a file → it turns into a .zip in your hand.** Drop it anywhere.

Plus two tiny replacements for heavyweight input apps:

| Tool | What it does | Memory | Replaces |
|---|---|---|---|
| **circlezip** (inside gesturebtn) | Drag file(s), draw two circles → you're now dragging a zip | — | right-click → Compress |
| **gesturebtn** | Logitech MX Master thumb gesture button (swipe = switch Space, up = Mission Control, down = App Exposé) | ~9–16 MB (~3 MB without circlezip) | Logi Options+ (~90–120 MB) |
| **keyswap** | Key remapping (L-Cmd ↔ L-Ctrl, R-Cmd → F18 for input-source toggle) | 0 MB (runs 3 s, exits) | Karabiner-Elements (~117 MB) |

A few C / Objective-C files. No dependencies beyond Xcode Command Line Tools. Windows version in [`windows/`](windows/README.md) (builds in CI, not yet tested on real hardware).

## circlezip

1. Start dragging a file (or several) in Finder.
2. While holding the button, draw two circles (within 2 s). You hear a *tink*.
3. The cursor now carries a **zip** instead. Drop it on any folder → the zip is written there (same format as Finder's *Compress*). The original stays where it was. Press Esc to cancel. Big files take a moment before the zip appears under the cursor — keep holding.

How it works: a listen-only event tap measures accumulated rotation of the drag. The drag pasteboard tells it whether a *file* is being dragged (rubber-band selections, window moves and text drags are ignored). It cancels Finder's drag, builds the zip in a cache folder with `ditto` (same as Finder's *Compress*), then a tiny transparent window takes over the still-held button and starts a new drag carrying that real file — so any folder accepts it instantly. (A file-promise version was tried first; Finder ignored drops made before it had finished hovering.)

## gesturebtn

Talks HID++ 2.0 to the mouse (`REPROG_CONTROLS_V4`, CID `0x00C3`) and diverts the gesture button with raw XY — the same mechanism Options+ uses. Bluetooth-direct MX Master 2S/3/3S. Re-applies on reconnect, wake, and every 60 s.

## keyswap

Uses macOS's built-in `UserKeyMapping` (same as `hidutil`), re-applied by a LaunchAgent at login, keyboard connect and wake. Edit the `MAP` table in `keyswap/keyswap.c`.

## Install

```bash
xcode-select --install          # if needed
git clone https://github.com/bkw1769/mac-input-lite.git
cd mac-input-lite
./install.sh                    # or: ./install.sh gesturebtn
```

gesturebtn needs **Input Monitoring** and **Accessibility** (System Settings → Privacy & Security). It restarts itself within 15 s after you grant them.

```bash
./gesturebtn/gesturebtnctl status | log | on | off | swap | circlezip | uninstall
./keyswap/keyswapctl status | on | off | uninstall
./uninstall.sh
```

Don't run it alongside Logi Options+ (both grab the same button).
