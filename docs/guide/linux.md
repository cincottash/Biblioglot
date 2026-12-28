# Biblioglot on Linux (experimental)

[← Guide](README.md)

The AppImage is built and started automatically on every change, but it hasn't been used on a real Linux desktop yet: please
[report](https://github.com/cincottash/Biblioglot/issues) what doesn't work.

## Start it

1. Download
   **[Biblioglot-x86_64.AppImage](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot-x86_64.AppImage)**
   (an [AppImage](https://appimage.org): one file, nothing to install).
2. Run `chmod +x Biblioglot-x86_64.AppImage`, then start it (or tick *Allow executing file as program* in its *Properties* and
   double-click it).

## What it needs

- **64-bit Intel or AMD Linux.**
- **X11, or XWayland:** it runs through X11; on a Wayland desktop it uses XWayland, which most desktops turn on by default.
- **For reading aloud:** speech-dispatcher with espeak-ng.
- **For a Gemini key:** the system's key store, where the key is kept.

It can also be [built from source](development.md#building-from-source).
