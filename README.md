# Ghibli Music Box

A Ghibli-themed music box player running on **Milk-V Duo** (RISC-V, CV1800B SoC). Plays animated GIFs on an ST7789 LCD while streaming matching music through a PCM5102 DAC. Supports switching between GIF player mode and a real-time clock/calendar display, controlled by hardware buttons.

---

## Hardware

| Component | Part |
|-----------|------|
| Board | Milk-V Duo (CV1800B, RISC-V) |
| Display | ST7789 1.56" 240×320 (SPI, RGB/BGR565) |
| Audio DAC | PCM5102 (I2S) |
| RTC | DS3231 (I2C) |
| Buttons | GPIO (UP / DOWN / HOLD) |

> **Note:** Linux kernel patches to enable the ST7789 framebuffer driver and DS3231 RTC driver will be added separately.

---

## Architecture

The system is made up of three cooperating daemons communicating over a **Unix Domain Socket (UDS) event bus**:

```
┌──────────────────┐     EVT_BTN_UP/DOWN        ┌───────────────────┐
│  display_manager │ ──────────────────────────► │                   │
│  (ghibli_gif)    │ ◄────────────────────────── │    event_bus      │
│                  │  EVT_GIF_TO_CALENDAR        │   (IPC broker)    │
│  Renders GIF /   │  EVT_CALENDAR_TO_GIF        │                   │
│  Calendar on LCD │                             │  /tmp/event_bus   │
└──────────────────┘                             │       .sock       │
         │                                       │                   │
         │  EVT_GIF_CHANGED                      └───────────────────┘
         ▼                                                 ▲
┌──────────────────┐                                       │
│  music_player    │   EVT_VOLUME_UP/DOWN                  │
│                  │ ◄─────────────────────────────────────┘
│  PCM5102 / ALSA  │
└──────────────────┘
```

### Daemons

| Binary | Source | Role |
|--------|--------|------|
| `IPC/event_bus` | `IPC/event_bus.c` | Central pub/sub broker. Single-threaded, epoll-driven. Routes events to all subscribers whose bitmask matches. |
| `ghibli_gif/display_manager` | `ghibli_gif/display_manager.c` | Reads pre-converted `.bin` GIF files from `/opt/ghibli_gif/`, blits frames directly to `/dev/fb0`. Reacts to button events (next/prev GIF, mode switch). Publishes `EVT_GIF_CHANGED` when the active GIF changes. |
| `music_player/music_player` | `music_player/music_player.c` | Subscribes to `EVT_GIF_CHANGED`, looks up the matching WAV file from a config file, and streams it to the PCM5102 via TinyALSA in a looping playback thread. Handles `EVT_VOLUME_UP` / `EVT_VOLUME_DOWN` in real-time. |

### IPC Event Types

Defined in [IPC/ipc_protocol.h](IPC/ipc_protocol.h):

| Event | Direction | Description |
|-------|-----------|-------------|
| `EVT_BTN_UP` / `EVT_BTN_DOWN` / `EVT_BTN_HOLD` | button daemon → bus | Physical button presses |
| `EVT_VOLUME_UP` / `EVT_VOLUME_DOWN` | button daemon → bus | Volume control |
| `EVT_GIF_CHANGED` | display_manager → bus | Active GIF changed (carries name + index) |
| `EVT_GIF_TO_CALENDAR` / `EVT_CALENDAR_TO_GIF` | any → bus | Mode switch between GIF player and clock display |

---

## Directory Structure

```
.
├── IPC/
│   ├── event_bus.c          # Broker daemon
│   ├── bus_client.c/.h      # Client library (connect/subscribe/send/recv)
│   ├── ipc_protocol.h       # Wire format, event types, payload structs
│   ├── test_publisher.c     # Test: inject arbitrary events
│   └── test_subscriber.c    # Test: monitor all events (button simulator)
│
├── ghibli_gif/
│   ├── display_manager.c    # Main GIF/calendar display daemon
│   ├── rtc.c/.h             # DS3231 RTC sync (periodic drift correction)
│   ├── text_util.c/.h       # Bitmap font renderer for clock/calendar overlay
│   ├── gifctl.c             # CLI tool to send commands to display_manager
│   ├── gif2bin.py           # Convert GIF → raw .bin frames (host tool)
│   ├── img2bin.py           # Convert static image → .bin (host tool)
│   └── gif_bin/             # Pre-converted GIF binary assets
│
├── music_player/
│   ├── music_player.c       # Music player daemon
│   ├── utils.c/.h           # WAV playlist helpers
│   ├── adc_volume_ctrl.c    # Utility to control CV1800B ADC gain via ioctl
│   └── tinyalsa.h           # TinyALSA header
│
├── tinyalsa/                # TinyALSA library (cross-compiled for RISC-V musl)
├── gif_to_wave.conf.example # Example GIF→WAV mapping config
└── CONFIG_README.md         # Config file documentation
```

---

## Display Modes

### GIF Mode
Streams pre-converted binary GIF frames to `/dev/fb0` at ≥25 FPS. Buttons cycle through all `.bin` files in `/opt/ghibli_gif/`. On each GIF change, `EVT_GIF_CHANGED` is published so `music_player` can start the matching track.

### Calendar Mode
Renders a real-time clock overlay on a background image (`/opt/ghibli_bg/`):
- **HH:MM:SS** — large 2× scaled bitmap font, centered
- **YYYY/MM/DD** — 2× scaled, centered below
- **Day of week** — 1× scaled

Triggered by `EVT_GIF_TO_CALENDAR` / `EVT_CALENDAR_TO_GIF`.

---

## Music Mapping

Music is configured in `/opt/config/gif_to_wave.conf` (no recompilation needed):

```ini
# gif_name=wav_filename
chihiro=spirited_away.wav
sophie=howls_moving_castle.wav
sosuke=ponyo.wav
```

WAV files must be placed in `/opt/ghibli_music/`. See [CONFIG_README.md](CONFIG_README.md) and [gif_to_wave.conf.example](gif_to_wave.conf.example) for full details.

---

## Building

**Toolchain:** `riscv64-unknown-linux-musl` (from Milk-V Duo SDK buildroot)

```bash
# Build IPC broker and test tools
cd IPC && make all tests

# Build display_manager and gifctl
cd ghibli_gif && make

# Build music_player (requires TinyALSA and Duo SDK sysroot)
cd music_player && make
```

The Makefiles expect the Duo buildroot SDK at `~/Desktop/duo-buildroot-sdk/`. Adjust `CROSS_COMPILE` and `SYSROOT` paths if your SDK is elsewhere.

### GIF Asset Conversion (host)

```bash
# Convert a GIF to the raw binary format used by display_manager
python3 ghibli_gif/gif2bin.py input.gif output.bin [width] [height]

# Convert a static image (calendar background, etc.)
python3 ghibli_gif/img2bin.py input.png output.bin
```

Output `.bin` files go to `/opt/ghibli_gif/` on the device.

---

## Deployment

```bash
# Copy binaries to device (adjust IP as needed)
scp IPC/event_bus ghibli_gif/display_manager music_player/music_player root@192.168.42.1:/opt/

# Copy GIF assets
scp ghibli_gif/gif_bin/* root@192.168.42.1:/opt/ghibli_gif/

# Copy WAV music files
scp *.wav root@192.168.42.1:/opt/ghibli_music/

# Copy config
scp gif_to_wave.conf.example root@192.168.42.1:/opt/config/gif_to_wave.conf
```

### Running

Start daemons in order (event_bus must come first):

```bash
/opt/event_bus &
/opt/display_manager &
/opt/music_player &
```

---

## Tools & Utilities

### `gifctl` — CLI control for display_manager

Sends commands over `/tmp/ghibli_gif.sock`:

```bash
gifctl next          # Next GIF
gifctl prev          # Previous GIF
gifctl play <name>   # Play a specific GIF by name
```

### `test_subscriber` — Event monitor / button simulator

Subscribes to all button and GIF events and prints them to stdout. Useful for debugging the IPC bus without physical hardware:

```bash
./IPC/test_subscriber
# [12:34:56] Button UP
# [12:34:57] GIF changed to: chihiro (index=0)
```

### `test_publisher` — Inject events

Publishes arbitrary events onto the bus for testing.

### `adc_volume_ctrl` — Hardware volume

Controls the CV1800B on-chip ADC/DAC gain directly via ioctl on `/dev/cvitekaadc`:

```bash
./adc_volume_ctrl <left_vol> [right_vol]   # Volume: 0–24 (0 to 48 dB in 2 dB steps)
```

---

## RTC Sync

`display_manager` periodically reads the DS3231 over `/dev/rtc0` and corrects `CLOCK_REALTIME` if drift exceeds ±2 seconds. Requires `CAP_SYS_TIME` (run as root or set the capability).

Manual one-shot sync:

```bash
./ghibli_gif/sync_rtc
```

---

