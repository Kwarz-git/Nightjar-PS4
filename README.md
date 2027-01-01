# Nightjar for PS4

![The Games and Settings pages](docs/menu.jpg)

*The menu, captured in the shadPS4 emulator.*

An unofficial port of [Nightjar](https://github.com/RamazanKara/nightjar), a Moonlight client, to
**jailbroken PS4 consoles (GoldHEN)**, with a controller-driven menu. Stream your PC to your PS4
from [Rubylight](https://github.com/RamazanKara/Rubylight) or
[Sunshine](https://github.com/LizardByte/Sunshine).

## Status

Early, and tried on one console with Rubylight on Linux. Streaming at 1080p works with the PS4's
video decoder (about 12 ms a picture), and the controller reaches the PC as an Xbox controller. The
PlayStation controller mode did not work there; it probably needs the `uhid` module on the PC.
Demanding games and Sunshine have not been measured or tried.

## Usage

1. On the PC, install Rubylight or Sunshine.
2. On the PS4, install the `.pkg` with the Package Installer and start **Nightjar**.
3. **PC** tab: enter your PC's IP address.
4. The first time, a PIN is shown: type it into the PC's web console (`https://localhost:47990`).
5. **Games** tab: Cross starts or resumes, Square quits the running game.
6. During a stream, **OPTIONS + touchpad click** returns to the menu.

Resolution, frame rate, bitrate, streamed screen, sound, controller and more are on the
**Settings** tab. They are kept in `/data/nightjar/`, next to the log, `log.txt` (the run before: `log-previous.txt`).

## Limits

H.264 only, stereo sound, one controller. Video is decoded by the PS4's video decoder (**Video
decoder** in the settings; **Processor** is the fallback). Use a network cable if the picture skips.
Not done yet: frame pacing, game cover art, automatic PC discovery, rumble, keyboard and mouse.

## Layout

| Folder | Contents |
| --- | --- |
| `nightjar` | Upstream Nightjar (submodule, unmodified) |
| `ps4/engine` | C bridge to the Rust engine `nightjar-core` |
| `ps4/app` | Menu, screen, sound, controller; `platform.c` and `sockets.c` adapt the engine to the PS4 kernel |
| `ps4/scripts` | Builds FFmpeg and Opus for the PS4; draws the font and logo files |

## Building

On Linux, with `git`, `make`, `clang`, `lld`, `llvm`, `nasm`, `cmake`, `ninja`, a nightly Rust with
`rust-src`, and
[OpenOrbis v0.5.4](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/tag/v0.5.4).
`PkgTool.Core` also needs `libssl.so.1.1` (through `LD_LIBRARY_PATH` if need be).

```bash
git submodule update --init nightjar
```

```bash
export OO_PS4_TOOLCHAIN=/path/to/OpenOrbis/PS4Toolchain
```

```bash
make -C ps4
```

The package is written to `ps4/build/app/`.

## Credits and licence

GPL-3.0, like Nightjar, whose engine and logo this port uses. The menu text is drawn with the
[Inter](https://github.com/rsms/inter) font (SIL Open Font License). The hardware decoder is a patch to FFmpeg from
[switchfin](https://github.com/dragonflylee/switchfin), following the Moonlight-ps4 project; see
[ps4/patches](ps4/patches/README.md). FFmpeg and Opus are built
from their own sources under their own licences. Not affiliated with Sony or the Nightjar authors.
