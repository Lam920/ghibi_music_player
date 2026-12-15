# Ghibli Music Box

A Ghibli-themed music box player running on **Milk-V Duo** (RISC-V, CV1800B SoC). Plays animated GIFs on an ST7789 LCD while streaming matching music through a PCM5102 DAC. Supports switching between GIF player mode and a real-time clock/calendar display, controlled by hardware buttons.

---

## Hardware

| Component | Part |
|-----------|------|
| Board | Milk-V Duo (CV1800B, RISC-V, single-core) |
| Display | ST7789 1.56" 240×320 (SPI, BGR565) |
| Audio DAC | PCM5102 (I2S) |
| RTC | DS3231 (I2C) |
| Buttons | GPIO (UP / DOWN / HOLD) |

> **Note:** Linux kernel patches to enable the ST7789 framebuffer driver and DS3231 RTC driver are maintained separately.

---

## Architecture

### System Overview

Three cooperating daemons communicate over a **Unix Domain Socket (UDS) event bus** using a pub/sub model:

```
┌──────────────────────────────────────────────────────────────┐
│                        event_bus                             │
│              /tmp/event_bus.sock  (SOCK_SEQPACKET)           │
│          Single-threaded epoll broker — serializes all IPC   │
└───────┬──────────────────────────────────────┬───────────────┘
        │                                       │
        │  subscribe / publish                  │  subscribe / publish
        ▼                                       ▼
┌───────────────────┐                 ┌──────────────────────┐
│  display_manager  │                 │    music_player       │
│                   │  EVT_GIF_       │                       │
│  State Machine +  │─ CHANGED ──────►│  State Machine +      │
│  Event Queue      │                 │  Event Queue          │
│                   │                 │                       │
│  Main thread:     │                 │  Main thread:         │
│  event loop       │                 │  event loop           │
│                   │                 │                       │
│  Render thread:   │                 │  Playback thread:     │
│  GIF / Calendar   │                 │  TinyALSA PCM5102     │
└───────────────────┘                 └──────────────────────┘
        ▲                                       ▲
        └──────────────────┬────────────────────┘
                           │
               EVT_BTN_UP / EVT_BTN_DOWN
               EVT_GIF_TO_CALENDAR / EVT_CALENDAR_TO_GIF
               EVT_VOLUME_UP / EVT_VOLUME_DOWN
                    (button daemon, future)
```

---

### display_manager — Internal Architecture

Each process uses a **State Machine (SM) + Event Queue** pattern inspired by QP/C (Miro Samek):

```
                    ┌─────────────────────────────────────────┐
                    │           display_manager process        │
                    │                                          │
  UDS socket ──────►│  poll_events()                           │
  (non-blocking)    │      │ recv() drain loop                 │
                    │      │ push to evt_queue                 │
                    │      ▼                                   │
                    │  ┌──────────┐    Fsm_dispatch()          │
                    │  │evt_queue │──────────────────────────► │
                    │  │(ring buf)│    State Machine (Fsm)     │
                    │  └──────────┘                            │
                    │                   ┌──────────────────┐   │
                    │                   │  state_gif       │   │
                    │   ENTRY:          │  ENTRY: subscribe│   │
                    │   start thread ──►│         mmap gif │   │
                    │                   │         start    │   │
                    │   EXIT:           │         thread   │   │
                    │   stop thread ◄───│  EXIT:  stop     │   │
                    │                   │         join     │   │
                    │                   │         munmap   │   │
                    │                   └──────────────────┘   │
                    │                   ┌──────────────────┐   │
                    │                   │  state_calendar  │   │
                    │                   │  ENTRY: subscribe│   │
                    │                   │         start    │   │
                    │                   │         thread   │   │
                    │                   │  EXIT:  stop     │   │
                    │                   │         join     │   │
                    │                   └──────────────────┘   │
                    │                                          │
                    │  ┌──────────────────────────────────┐   │
                    │  │         Render Thread            │   │
                    │  │  (pthread, runs independently)   │   │
                    │  │                                  │   │
                    │  │  while (!render_stop) {          │   │
                    │  │    if (reload) load_new_gif()    │   │
                    │  │    memcpy(frame → /dev/fb0)      │   │
                    │  │    clock_nanosleep(ABSTIME)      │   │
                    │  │  }                               │   │
                    │  │  munmap + close gif              │   │
                    │  └──────────────────────────────────┘   │
                    └─────────────────────────────────────────┘
```

**Main thread** runs a tight event loop — no blocking calls:

```
while (running) {
    poll_events();              // non-blocking recv drain → evt_queue
    while (!queue_empty()) {
        Fsm_dispatch(pop());    // SM handles event, may TRAN to new state
    }
    nanosleep(1ms);             // yield CPU to render thread
}
```

**Render thread** owns the GIF/calendar rendering independently:

```
GIF mode:                           Calendar mode:
─────────────────────────────       ──────────────────────────────
open + mmap gif file (ENTRY)        load_background (cached by day)
loop:                               loop:
  if reload_flag:                     resync_rtc_if_needed()
    munmap old                        render_calendar_frame(fbmem)
    mmap new gif                      clock_nanosleep(500ms, ABSTIME)
  memcpy(frame → fbmem)
  clock_nanosleep(delay, ABSTIME)
munmap gif (on exit)
```

`clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)` compensates for processing time — no frame drift.

---

### State Machine

Flat FSM modeled after QP/C. Each state is a `StateHandler` function:

```
         EVT_GIF_TO_CALENDAR
  ┌──────────────────────────────────┐
  │                                  │
  ▼                                  │
state_gif ──────────────────────► state_calendar
  ▲                                  │
  │                                  │
  └──────────────────────────────────┘
         EVT_CALENDAR_TO_GIF

  EVT_BTN_UP / EVT_BTN_DOWN:
  state_gif → set reload_flag → SM_HANDLED (no transition, thread reloads in-place)
```

SM signals `SM_ENTRY_SIG` / `SM_EXIT_SIG` are internal — never published to the event bus.

---

### IPC Events

Defined in [IPC/ipc_protocol.h](IPC/ipc_protocol.h):

| Event | Publisher | Subscriber | Description |
|-------|-----------|------------|-------------|
| `EVT_BTN_UP` / `EVT_BTN_DOWN` | button daemon | display_manager | Physical button — next/prev GIF |
| `EVT_BTN_HOLD` | button daemon | — | Long press (reserved) |
| `EVT_VOLUME_UP` / `EVT_VOLUME_DOWN` | button daemon | music_player | Volume control |
| `EVT_GIF_CHANGED` | display_manager | music_player | Active GIF changed (name + index payload) |
| `EVT_GIF_TO_CALENDAR` | any | display_manager | Switch to calendar mode |
| `EVT_CALENDAR_TO_GIF` | any | display_manager | Switch back to GIF mode |

Wire format (`ipc_event_t`): magic `0xEB` · type · timestamp · payload\_len · payload\[128\].

---

## Directory Structure

```
.
├── IPC/
│   ├── event_bus.c          # Broker daemon (epoll, single-threaded)
│   ├── bus_client.c/.h      # Client library (connect/subscribe/publish/recv)
│   ├── ipc_protocol.h       # Wire format, event types, payload structs
│   ├── evt_queue.h/.c       # Ring buffer event queue (single-producer/consumer)
│   ├── sm.h/.c              # State machine engine (QP/C-inspired flat FSM)
│   ├── test_publisher.c     # Inject arbitrary events for testing
│   └── test_subscriber.c    # Monitor all events on the bus
│
├── ghibli_gif/
│   ├── display_manager_v2.c # SM+EventQueue display daemon (active)
│   ├── display_manager.c    # Legacy display daemon (kept for reference)
│   ├── display_manager.h    # DisplayManager_t struct, logging macros
│   ├── rtc.c/.h             # DS3231 RTC sync (periodic drift correction)
│   ├── text_util.c/.h       # Bitmap font + calendar frame renderer
│   ├── gifctl.c             # CLI tool to inject gifctl commands
│   ├── gif2bin.py           # Convert GIF → raw .bin frames (host tool)
│   └── img2bin.py           # Convert static image → .bin (host tool)
│
├── music_player/
│   ├── music_player.c       # Music player daemon (TinyALSA, pthread playback)
│   ├── utils.c/.h           # WAV playlist helpers
│   └── adc_volume_ctrl.c    # CV1800B ADC gain control via ioctl
│
├── tinyalsa/                # TinyALSA (cross-compiled for RISC-V musl)
├── docs/
│   ├── README_v1.md         # Legacy architecture README
│   └── plan_phase2_full_ao.md  # Future: full Active Object + timerfd
├── gif_to_wave.conf.example # GIF→WAV mapping config example
└── CONFIG_README.md         # Config file documentation
```

---

## Display Modes

### GIF Mode
Streams pre-converted binary GIF frames directly to `/dev/fb0` via `memcpy`. Render thread maintains frame timing with `clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)` — no drift accumulation. Buttons cycle through all `.bin` files in `/opt/ghibli_gif/`. On each GIF switch, `EVT_GIF_CHANGED` is published so `music_player` starts the matching track.

### Calendar Mode
Renders a real-time clock overlay on a day-of-week background image (`/opt/ghibli_bg/`). Redraws every 500 ms:

- **HH:MM:SS** — large 2× scaled bitmap font, centered
- **DD/MM/YYYY** — 2× scaled, centered below
- **Day of week** — 1× scaled

Background is loaded from `/opt/ghibli_bg/<DAY>.bin` and cached — only re-read when the day changes.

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
cd IPC && make all

# Build display_manager_v2 (and legacy display_manager)
cd ghibli_gif && make

# Build music_player (requires TinyALSA and Duo SDK sysroot)
cd music_player && make
```

Makefiles expect the Duo buildroot SDK at `~/Desktop/duo-buildroot-sdk/`. Adjust `CROSS_COMPILE` if your SDK is elsewhere.

### GIF Asset Conversion (host)

```bash
# Convert a GIF to the raw binary format
python3 ghibli_gif/gif2bin.py input.gif output.bin [width] [height]

# Convert a static image (calendar background per day)
python3 ghibli_gif/img2bin.py input.png output.bin
```

Output `.bin` files: GIFs → `/opt/ghibli_gif/`, backgrounds → `/opt/ghibli_bg/<DAY>.bin` (e.g. `FRIDAY.bin`).

---

## Deployment

```bash
# Copy binaries
scp IPC/event_bus ghibli_gif/display_manager_v2 music_player/music_player \
    root@192.168.42.1:/bin/

# Copy GIF assets
scp ghibli_gif/gif_bin/* root@192.168.42.1:/opt/ghibli_gif/

# Copy calendar backgrounds
scp ghibli_gif/bg_bin/*.bin root@192.168.42.1:/opt/ghibli_bg/

# Copy WAV music files
scp *.wav root@192.168.42.1:/opt/ghibli_music/

# Copy config
scp gif_to_wave.conf.example root@192.168.42.1:/opt/config/gif_to_wave.conf
```

### Auto-start on Boot

`/mnt/system/auto.sh` starts all daemons in order:

```sh
/bin/event_bus &
sleep 1                    # wait for event_bus socket
/bin/music_player &
sleep 1
/bin/display_manager_v2 &
```

---

## Tools & Utilities

### `test_publisher` — Inject events

```bash
test_publisher up           # Button UP → next GIF
test_publisher down         # Button DOWN → prev GIF
test_publisher to_calendar  # Switch to calendar mode
test_publisher to_gif       # Switch back to GIF mode
test_publisher volup        # Volume up
```

### `test_subscriber` — Monitor bus

```bash
./IPC/test_subscriber
# [12:34:56] Button UP
# [12:34:57] GIF changed to: chihiro (index=0)
```

### `adc_volume_ctrl` — Hardware volume

```bash
./adc_volume_ctrl <left_vol> [right_vol]   # 0–24 (0 to 48 dB in 2 dB steps)
```

---

## RTC Sync

`display_manager_v2` periodically reads the DS3231 over `/dev/rtc0` and corrects `CLOCK_REALTIME` if drift exceeds ±2 seconds. Requires running as root.

Manual sync:

```bash
./ghibli_gif/sync_rtc
```

---

## Future Work (Phase 2)

Full **Active Object** architecture — see [`docs/plan_phase2_full_ao.md`](docs/plan_phase2_full_ao.md):

- Replace `clock_nanosleep` render thread with `timerfd` events
- Replace `nanosleep(1ms)` main loop poll with `epoll` (zero idle CPU)
- Chunk-based audio streaming (non-blocking playback thread)
