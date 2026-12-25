# PocketRock

Native openFPGA music player for Analogue Pocket (`onemouth.PocketRock`), powered by **unmodified upstream Rockbox `lib/rbcodec` codecs, DSP, and GNU Unifont** on stock **`openfpgaOS` / `openfpgaSDK` (`os25`, 95 MHz RV32IMAFC)** with **zero FPGA modifications**.

> **Note:** PocketRock is an independent project that reuses upstream Rockbox audio codecs (`lib/rbcodec`) and font data under GPL. It is not an official Rockbox port and is not affiliated with or endorsed by the Rockbox project.

## Features (v1.0.0)

- **Upstream Rockbox `lib/rbcodec` audio engine:**
  - AAC-LC / M4A (`aac.c`, `libfaad`, `libm4a`) and MP3 CBR/VBR (`mpa.c`, `libmad`)
  - Upstream Rockbox fixed-point DSP & resampler to 48 kHz I²S
  - Hardware-verified on Analogue Pocket: **~2.3× real-time decode speed, 0 underruns**
- **Unicode 16px UI (`16-GNU-Unifont.bdf`):** 22,141 glyphs covering ASCII, Latin Extended, CJK Unified Ideographs (Traditional & Simplified Chinese), Hiragana/Katakana, and fullwidth punctuation
- **Metadata & Embedded Cover Art:** M4A (`moov/ilst`, `covr`) and MP3 (ID3v2/v1, Xing/CBR, `APIC`) with JPEG/PNG downscaling to 102×102 RGB565
- **Now Playing (3 Views via `Y`):**
  1. Cover Art + Tags + 2-line synced lyrics + Progress Bar
  2. Full-screen 7-line synchronized `.lrc` lyrics
  3. Telemetry HUD (CPU clock, decode speed, audio backlog, underruns)
- **Playback & Persistence:**
  - ±10 s seek (`CODEC_ACTION_SEEK_TIME`), software volume (-40 to 0 dB), background browsing
  - Save-slot persistence (`pocketrock_0.sav`, CRC32-protected) for volume, WPS view, last folder, and resume position
  - Key-lock + black-screen mode (`Select`)

## Controls

| View | Button | Action |
|---|---|---|
| **Any** | `Select` | Toggle Key Lock + Black Screen |
| **Any** | `X` | Toggle File Browser / Now Playing |
| **Browser** | `Up` / `Down` | Move selection |
| **Browser** | `A` | Open folder / Play track |
| **Browser** | `B` | Parent folder |
| **Browser** | `Start` | Resume last saved track & position |
| **Now Playing** | `A` | Pause / Resume (saves state) |
| **Now Playing** | `B` | Return to File Browser (keeps playing) |
| **Now Playing** | `Y` | Cycle Cover / Full Lyrics / Telemetry HUD |
| **Now Playing** | `Up` / `Down` | Volume ±2 dB (-40 to 0 dB) |
| **Now Playing** | `Left` / `Right` | Seek -10 s / +10 s |
| **Now Playing** | `L1` / `R1` | Previous / Next track |

## SD Card Installation

1. Download `onemouth.PocketRock-v1.0.0.zip` from [Releases](https://github.com/onemouth/fpgarock/releases) and extract it to the root of your Analogue Pocket SD card (`Cores/`, `Assets/`, `Platforms/`).
2. Create a FAT32 disk image (`<= 4 GiB`, stock `os25` 32-bit data-slot limit) containing your `/Music` library and copy it to:
   ```
   Assets/pocketrock/common/music.img
   ```
3. On Analogue Pocket, launch **openFPGA → Other → PocketRock**.

## Build from Source

Requirements: `riscv64-unknown-elf-gcc` (RV32IMAFC), Python 3, Git, and SDL2 (optional, for desktop `app_pc`).

```bash
git clone https://github.com/onemouth/fpgarock.git
cd fpgarock
./scripts/fetch-deps.sh
make -j8 build package
```

Optional desktop SDL2 build:
```bash
make -j8 app_pc
```

## License & Credits

Licensed under **GNU GPL v3.0** (see [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE)).

- **Rockbox** (`lib/rbcodec`, `16-GNU-Unifont.bdf`) — GNU GPL v2+
- **openfpgaOS / openfpgaSDK (`os25`)** — Apache License 2.0
- **FatFs** (ChaN) — BSD-style license
- **stb_image** (Sean Barrett) — Public Domain / MIT
