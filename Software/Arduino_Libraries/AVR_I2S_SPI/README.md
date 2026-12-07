# AVR_I2S_SPI

**SD card sound playback on a 16 MHz ATmega32U4 — using software-driven I2S and carefully scheduled real-time processing.**

![Library](https://img.shields.io/badge/library-0.4.2-blue)
![Example](https://img.shields.io/badge/example-0.4.2%2016BITS%20EXP-blue)
![Platform](https://img.shields.io/badge/platform-ATmega32U4%20%2F%2016%20MHz-green)

AVR_I2S_SPI is the SPI/SD branch of the MYCA sound project, designed for radio-controlled model boats, aircraft and other models. It plays engine startup, variable-pitch running sounds, shutdown sounds and up to eight auxiliary sound effects through an external I2S amplifier such as the MAX98357A.

The aim is to make the most of a small Arduino Pro Micro: only 2.5 KiB of SRAM, limited program Flash and a 16 MHz CPU, without requiring an external audio decoder or FRAM.

## Features

- Direct playback from an SDHC card formatted as FAT32.
- Mono IMA ADPCM WAV decoding with a compact compressed-data buffer.
- Timer-generated I2S clocks and cycle-sensitive AVR assembly for DATA.
- Engine startup (`STA`), repeating idle/running sound (`IDL`) and shutdown (`STP`).
- Throttle-controlled engine pitch and separate plane/boat control modes.
- Eight auxiliary sound slots mapped to RCUL SW9–SW16.
- Auxiliary priority, with automatic engine resume when throttle remains active.
- Stop an auxiliary by activating its switch a second time.
- Optional proportional master volume via a PWM receiver channel.
- EEPROM storage of engine selection, model mode and volume settings.
- Compile-time options for engine-only or auxiliary-only use.
- USB serial console when playback is stopped.

> [!NOTE]
> The current SPI version plays **one sound at a time**. Auxiliary playback interrupts the engine instead of mixing both signals. Some internal API names still refer to the earlier mixer; they do not imply simultaneous playback support.

## Hardware and dependencies

### Reference hardware

- Arduino Pro Micro, ATmega32U4, 5 V / 16 MHz.
- SPI microSD interface and an SDHC card (4–8 GB recommended).
- MAX98357A I2S amplifier or a compatible receiver accepting the generated clock and word format.
- Suitable loudspeaker and power supply.
- RC receiver PWM output(s) and, for auxiliaries, a compatible RCUL serial-over-PWM switch encoder.

The library header explicitly requires an ATmega32U4 running at 16 MHz. Other AVR boards, the 8 MHz Pro Micro and ESP32 are not supported by this I2S implementation.

### Arduino libraries

| Library | Version / role |
| --- | --- |
| AVR_I2S_SPI | 0.4.2 — experimental PCM16 output and ADPCM decoder |
| [AVR_FatLite](../AVR_FatLite/) | 0.1.12 — SDHC, FAT32 and compressed audio streaming |
| RculPWMFastRead | 1.1.0 — fast PWM capture for AVR |
| RculRxSerialFast | 1.0.1 — RCUL serial decoding |
| RcNavyRcul / Rcul | Common RCUL interface |
| SPI, EEPROM | Arduino AVR core libraries |

The two RCUL libraries are dependencies of the supplied sound application, not of the low-level I2S serializer itself. Install them even when disabling RCUL in the example, since the current sketch includes their headers.

### Pinout — Pro Micro

| Pin | Function | AVR resource |
| --- | --- | --- |
| D0 | Engine throttle PWM input | PD2 / INT2 |
| D1 | Optional master-volume PWM input | PD3 / INT3 |
| D2 | I2S DATA / amplifier DIN | PD1 |
| D4 | RCUL SW9–SW16 input | PD4 / Timer1 ICP1 |
| D5 | I2S LRCLK / WS | PC6 / OC3A |
| D6 | RC signal-presence LED, active LOW | PD7 |
| D7 | Optional timing marker | PE6 |
| D8 | Reserved FRAM CS, held HIGH | PB4 |
| D9 | SD card CS | PB5 |
| D10 | I2S BCLK | PB6 / OC4B |
| D14 | SPI MISO | PB3 |
| D15 | SPI SCK | PB1 |
| D16 | SPI MOSI | PB2 |
| GND | Common ground | — |

D2 is used exclusively for I2S DATA; TWI/I²C is disabled. The SPI branch is separate from the original `AVR_I2S` I²C implementation and does not use external FRAM. Timer3 and Timer4 belong to the I2S clock generator, while Timer1 remains available for RCUL input capture. Avoid other libraries that reconfigure these resources or introduce long interrupt handlers.

Connect D2, D5 and D10 to the amplifier's DIN, LRC and BCLK inputs respectively. Connect the SD module to the SPI pins and D9. Use appropriate supply voltages and logic-level adaptation for the chosen modules; a bare microSD card is a 3.3 V device. A common ground is essential. Do not ground either speaker output of a bridge-tied MAX98357A amplifier.

## How the library works

```mermaid
flowchart LR
    SD[SDHC card] --> FAT[AVR_FatLite]
    FAT --> MAP[Contiguous sector mapping]
    MAP --> BUF[AVR_SD_Stream ring buffer]
    SD -->|Hardware SPI during playback| BUF
    BUF --> DEC[IMA ADPCM decoder]
    DEC --> GAIN[Q8 gain and PCM16 output]
    GAIN --> I2S[Timer clocks + assembly DATA]
    I2S --> AMP[MAX98357A]
    RC[Throttle / volume / RCUL] --> CTRL[Scheduled control callbacks]
    CTRL --> DEC
    CTRL --> BUF
```

### 1. Preparation takes place outside playback

At startup or when a sound is selected, `AVR_FatLite` mounts the card, resolves the short FAT paths and reads the WAV metadata. It verifies that each file occupies consecutive clusters, then prepares a compact descriptor of the sectors containing compressed audio data.

`AVR_SD_Stream` pre-fills its 256-byte ring buffer (255 usable bytes) before the I2S clocks start. The general FAT cache is 512 bytes. The real-time loop does not traverse FAT chains, search directories, allocate complete sound files or perform blocking filesystem reads.

### 2. Hardware timers generate the clocks

The ATmega32U4 has no dedicated I2S peripheral. Instead, Timer4 generates BCLK and Timer3 generates LRCLK/WS. The clocks are started with a controlled phase relationship. An AVR assembly loop synchronizes with their edges and drives DATA directly through the port register.

| Signal | Current SD playback configuration |
| --- | ---: |
| CPU clock | 16 MHz |
| LRCLK / frame rate | 7,812.5 Hz |
| BCLK | 500 kHz |
| Bits per channel slot | 32 |
| Useful sample resolution | 16 signed bits |
| Channel content | Same mono sample on left and right |
| Frame length | 64 bit clocks / 128 µs |

The 16 useful PCM bits occupy the high part of each 32-bit channel word; the remaining 16 bits are zero. Timer4 runs at twice its former BCLK rate, while Timer3 and LRCLK are unchanged. The nominal processing window remains 32 µs per channel (before synchronization overhead). Set `AVR_I2S_SPI_PCM16` to `0` in `src/AVR_I2S_SPI.h` and rebuild to restore the previous 8 useful bits / 16-bit slots / 250 kHz BCLK for comparison. The public `begin()` API accepts the nominal clock selectors `7812` and `15625`, but **the SD ADPCM playback routine only supports `begin(7812, 16)` in this release**.

### 3. The padding time is used for useful work

A complete stereo frame lasts 2,048 CPU cycles. Instead of spending the entire frame transmitting useful sample bits, the player uses the unused part of each channel word for processing.

```text
One I2S frame (64 BCLK periods, schematic)

 Left channel                       Right channel
┌──────────────┬──────────────────┬──────────────┬──────────────────┐
│ 16 sample bits│ padding / work   │ 16 sample bits│ padding / work   │
│              │ IRQ / RC / SPI   │ same sample  │ ADPCM + gain    │
└──────────────┴──────────────────┴──────────────┴──────────────────┘
```

During the left-channel padding, the loop opens controlled interrupt windows, services pending interrupts and chooses between the SD producer and a scheduled RC callback. Timer1 input capture and other pending RC interrupts are given priority over optional callback work. The SD producer advances the card read state machine, transferring at most two bytes per call. The right-channel padding is used to decode the next output sample, or occasionally an additional input sample for pitch/rate control.

The library checks the time remaining in selected processing windows and tracks work that crosses a word-select boundary. This counter is a timing warning, not an exact lost-frame count. Accurate timing is why arbitrary application code, blocking calls, serial printing and extra interrupts should not be inserted into the audio callback.

### 4. IMA ADPCM decoding and volume

IMA ADPCM stores a signed 16-bit predictor and step index in each block header, followed by 4-bit differential codes (low nibble first). The decoder reconstructs the predictor and updates the index for each code, using saturating arithmetic.

The optimized decoder uses a lookup table in program Flash (2,136 bytes) containing precomputed deltas and next-index values. It avoids a number of repeated arithmetic operations and does not consume SRAM for the table. The decoded 16-bit predictor is gain-scaled in signed 16-bit PCM, using a Q8 gain (0..256; unity is exact). Two AVR hardware multiplies and byte addition compute the scaled output without floating point or division per sample. Both output bytes are serialized MSB first. The legacy 8-bit mode retains its original gain routine.

A small fractional phase accumulator compensates for the 8,000 Hz source rate versus the 7,812.5 Hz output rate. The IDL phase uses a throttle-controlled step, consuming additional source samples when required to increase engine pitch. The nominal ratio rises to approximately 1.5 times the original engine speed. STA, STP and auxiliaries use the fixed-rate step. This is lightweight sample advancement, not a high-quality interpolating resampler.

The long-auxiliary decoder tracks unopened ADPCM blocks and remaining samples in the current block, using three 16-bit counters (six bytes total). The final block is trimmed to the exact `fact` count. No 32-bit decrement is performed for every sample. The compressed SD buffer and long-auxiliary logic are unchanged; V0.4.2 changes the I2S clock and serializer. Physical timing still needs validation.

### 5. USB and RC reception

The sound sketch disables native USB interrupts and detaches USB during playback to avoid unexpected timing delays. When playback finishes, USB is reattached asynchronously from the foreground after a short delay. It is normal for the USB serial port to disappear temporarily; the console is intended for standby, not for printing during audio.

The RC callback is divided into small slots for throttle measurement, motor-state updates, volume measurement, gain updates and RCUL decoding. RCUL message reception and checksum validation use separate callback windows. The SW16 message contains two switch-data bytes and a checksum (XOR with `0x55`); the first data byte is used for SW9–SW16. Rising edges, rather than continuously held switches, trigger sound actions.

## The sound application

Open **File → Examples → AVR_I2S_SPI → Sound_MYCA_AVR_I2S_SPI**. Keep the three example files together:

```text
Sound_MYCA_AVR_I2S_SPI/
├── Sound_MYCA_AVR_I2S_SPI.ino
├── Serial_Cmd.ino
└── AuxNames.h
```

### Engine state machine

```mermaid
flowchart TD
    OFF[Standby] -->|Throttle active| STA[STA: startup once]
    STA --> IDL[IDL: repeat with variable pitch]
    IDL -->|Neutral for 5 seconds; loop boundary| STP[STP: shutdown once]
    STP --> OFF
    STA -->|Auxiliary requested| AUX[Play priority auxiliary]
    IDL -->|Auxiliary requested| AUX
    AUX -->|Finished or toggled off; throttle active| IDL
    AUX -->|Finished; throttle inactive| OFF
    OFF -->|Auxiliary requested| AUX
```

The diagram illustrates the main transitions. In particular, if an auxiliary is launched from standby rather than interrupting an engine, a subsequent engine start uses STA normally. Auxiliary playback reuses the same SD stream and decoder, temporarily replacing the engine sector mapping. After the auxiliary, the engine mapping is rebuilt. If other auxiliary requests are queued, they are processed before engine playback resumes.

| Model mode | Control convention |
| --- | --- |
| `plane` (default) | 1,000 µs stopped; starts at 1,100 µs; increasing throttle raises pitch. |
| `boat` | 1,500 µs neutral; both directions are mapped symmetrically towards 1,000/2,000 µs. |

In boat mode, the 1,100 µs normalized start threshold corresponds to an offset of 50 µs from neutral. When throttle remains below the start threshold for five seconds, the player requests shutdown at an IDL loop boundary. The LED on D6 indicates valid throttle PWM reception independently of engine playback.

### Auxiliary sounds

One WAV can be assigned to each of SW9 through SW16. Activating a switch starts the sound once. Activating the same switch again, after releasing or switching it off, stops the current auxiliary. Other pending switch requests are stored as a bit mask, with the lowest-numbered pending switch handled first.

If the engine was running, the auxiliary interrupts it. With active throttle, the engine resumes directly in IDL rather than repeating startup. If throttle is no longer active, the engine remains stopped.

### Volume

The EEPROM defaults are **25% engine volume** and **20% auxiliary volume**. The D1 input optionally multiplies those settings by a common proportional gain. With no valid volume signal, configured volumes are used directly after the input timeout.

| D1 PWM | Behavior |
| --- | --- |
| At or below 1,100 µs | Master sound OFF, after validation |
| At or above 1,140 µs | Sound can restart, with proportional gain |
| 1,500 µs | Approximately half of the configured volume |
| 2,000 µs | Full configured volume |

The separate OFF/ON thresholds provide hysteresis. Master mute stops playback immediately through the exit request rather than playing the engine shutdown clip.

### Build options (example sketch)

```cpp
#define ENABLE_MOTOR       1
#define ENABLE_RCUL        1
#define ENABLE_RCUL_DEBUG  0
#define ENABLE_RC_VOLUME   1
```

| ENABLE_MOTOR | ENABLE_RCUL | Operating mode |
| ---: | ---: | --- |
| 1 | 1 | Engine plus priority auxiliaries (default) |
| 1 | 0 | Engine only |
| 0 | 1 | Auxiliaries only; no `ENGINES` folder required |
| 0 | 0 | No sound trigger |

Setting `ENABLE_RCUL_DEBUG` to `1` enables the extra RCUL reception and preemption counters. Setting `ENABLE_RC_VOLUME` to `0` disables the D1 input and uses configured volumes. The callback schedule remains consistent across these configurations. In auxiliary-only mode, D0 still serves the PWM-presence LED.

## SD card preparation

Use an SDHC card, preferably 4–8 GB, formatted as FAT32 with [SD Memory Card Formatter](https://www.sdcard.org/downloads/formatter/). FAT16, SDSC and exFAT are not supported. Back up existing files before formatting, then copy all sound files to the freshly formatted card in one operation. This favors contiguous allocation, but does not guarantee it.

If a distribution includes a `SD_CONTENT` directory, copy its **contents**, not the enclosing directory, to the root of the SD card:

```text
SD card root/
├── ENGINES/
│   ├── VAPEUR/
│   │   ├── STA.WAV
│   │   ├── IDL.WAV
│   │   └── STP.WAV
│   └── DIESEL/
│       ├── STA.WAV
│       ├── IDL.WAV
│       └── STP.WAV
└── AUXILIAR/
    ├── 9_BRUME.WAV
    ├── 10_HORN.WAV
    ├── 11_GULL.WAV
    └── 12_DOLP.WAV
```

The example names above are illustrative. Engine directory names may contain 1–8 characters from `A–Z`, `0–9`, `-` and `_`. All three engine WAVs are required for normal motor mode. The default engine name is `VAPEUR`.

Auxiliary files must use a FAT 8.3 name beginning with `9_` or `10_` through `16_`, followed by a nonempty label and the `.WAV` extension. Only one file per button should be present. Use `AUXILIAR`, not `AUX` (a reserved Windows device name). The filesystem uses short FAT names, not Windows long filenames.

### Supported WAV format

| Parameter | Required value |
| --- | --- |
| Container | RIFF/WAVE |
| Codec | IMA ADPCM, format `0x0011` |
| Source rate | 8,000 Hz |
| Channels | Mono |
| Encoded bits | 4 |
| Block size | 1,024 bytes |
| Samples per block | 2,041 |
| Sample count | Mandatory 32-bit `fact` chunk; engines: 1–65,535; auxiliaries: 1–2,400,000 samples |
| Maximum duration | Engine phases: ~8.19 s; auxiliary clips: 300 s |

The `fmt ` and `fact` chunks must be present before `data`, and the data must consist of complete blocks. The actual valid sample count trims the final block. The engine phase limit is unchanged; IDL may loop indefinitely. Auxiliaries can contain up to 1,176 blocks.

The companion PC tools, **Generateur_Moteurs_SD V1.0** and **Generateur_Auxiliaires_SD V2.2**, generate the required audio profile. The auxiliary tool supports individual speed adjustment (100% by default) and ADPCM preview. Slowing high-frequency effects before encoding can make them sound cleaner within the restricted bandwidth, at the cost of lower pitch and longer duration.

V0.4.1 and later support auxiliary music up to five minutes after speed correction. Use the same switch again (OFF then ON for a maintained switch) to stop playback; the engine resumes in IDL if requested. The card format, wiring and WAV codec are unchanged.

## Check the card before playback

Open the independent `SD_WAV_Check` example supplied by AVR_FatLite. Upload it, open the Serial Monitor at 115200 baud and wait for the results. Send `t` to repeat the check.

It checks WAV format, required engine phases, auxiliary names and duplicates, fragmentation, data readability and ADPCM block indices. A fragmented file must be recopied contiguously. Once all required files pass, upload the sound sketch again. The diagnostic example is not linked into the sound firmware and therefore does not consume its program memory.

See the [AVR_FatLite README](../AVR_FatLite/README.md) for diagnostic details and limitations.

## Serial console

Open the Arduino Serial Monitor at **115200 baud** with a newline or carriage-return line ending. Press ENTER during the initial three-second window, or while the application is in standby, to enter the console. The USB port is intentionally unavailable during audio playback.

| Command | Function |
| --- | --- |
| `?` | Display the command summary. |
| `d` | Show SD/FAT/stream error codes, timing warnings, RCUL status, volumes and model settings. |
| `m` | List engine directories (when engine support is enabled). |
| `m DIESEL` | Validate and select an engine; save selection to EEPROM. |
| `a` | List detected auxiliary WAVs. |
| `v` / `va` | Show configured engine and auxiliary volumes. |
| `v 25` | Set engine volume to 25% and save. |
| `va 20` | Set auxiliary volume to 20% and save. |
| `model` | Show the selected model mode. |
| `model plane` | Select plane mode and save. |
| `model boat` | Select boat mode and save. |
| `q` | Leave console and return to standby. |

Volumes accept integer percentages from 0 to 100. The current EEPROM format is V3; incompatible older formats are initialized to default values rather than migrated. Invalid engine changes are rejected, and the previous engine's mapping is rebuilt.

`SD FRAGMENTED` indicates a fragmentation failure encountered during audio preparation. The `Late` count is the most recent playback timing warning count and can wrap at 65,536. With debug enabled, `RCUL total/motor` and `Motor edges/aux` help diagnose auxiliary triggering during engine playback. SW9–16 status is shown as a hexadecimal current/latched-edge bit mask.

## Low-level API overview

The main application is the recommended integration example. The key public functions are:

| Method | Role |
| --- | --- |
| `I2S_SPI.begin(7812, 16)` | Start the SD playback clock configuration. |
| `I2S_SPI.playAdpcmSd(stream, volume, tick)` | Play a prepared, prefilled stream until completion, requested exit or fault. Requires a valid bounded callback. |
| `I2S_SPI.requestMixedExit()` | Request termination of the currently playing stream. |
| `I2S_SPI.setRcToneStep(step)` | Change the fractional source step for IDL from the callback. |
| `I2S_SPI.setAdpcmMixedVolumes(volume, 0)` | Update active-stream gain from the callback. The second argument is reserved. |
| `I2S_SPI.end()` | Stop I2S clocks and clear DATA. |
| `I2S_SPI.rcLateCount()` | Read the playback timing warning counter after playback. |
| `suspendUSB()` / `resumeUSBAsync()` / `serviceUSB()` | Manage native USB around playback. |

`playAdpcmSd()` is a synchronous, timing-critical playback loop, not an asynchronous audio task. Prepare and start the SD stream first, keep the callback bounded, and stop the SD stream after I2S has stopped. See the supplied sketch for the complete lifecycle, USB handling and fault recovery. The legacy `adpcmAuxBusy()` currently always returns false; auxiliary state is managed by the example sketch.

## Memory, validation and current limits

The contiguous streaming design removes the former 48-run sector map and avoids FAT traversal during sound playback. The V0.4.0a example also makes detailed diagnostics optional and removes obsolete EEPROM migration and disabled console code.

| Reference | Flash usage | Global SRAM usage |
| --- | ---: | ---: |
| V0.3.9b, measured on the reference setup | 28,028 / 28,672 bytes | 1,609 / 2,560 bytes |
| V0.4.0, user-reported Arduino build | 94% (IDE display) | Not recorded here |
| V0.4.0a CLEAN, user-reported Arduino build | 93% (IDE display) | Not recorded here |

Exact usage depends on the AVR core, compiler, options and dependencies. Recorded host tests cover FAT/SD streaming, 16 engine sets, RCUL preemption logic and the eight engine/RCUL/debug build combinations. Host tests do not verify physical AVR timing or audio quality. The reference user confirmed auxiliary triggering during motor playback on V0.3.9b; V0.4.0 and V0.4.0a were subsequently built and tested on the reference setup. Some high-frequency auxiliary sounds remain quality-sensitive.

V0.4.2 host tests pass exhaustive gain arithmetic, the old sample boundary, full five-minute playback and RCUL toggle-stop logic. The isolated production serializer and gain assembly also compile to AVR objects with Clang. A full Arduino AVR-GCC build, memory use, actual bit alignment/timing and real sound quality remain to be verified.

Current limitations:

- One active sound stream; no simultaneous engine/auxiliary mixing.
- Fixed 8 kHz source profile. High-frequency effects and music remain bandwidth-limited. PCM16 reduces additional output quantization but cannot recover information lost in the original WAV or ADPCM compression.
- Engine phases: 65,535 samples maximum. Auxiliaries: 2,400,000 samples (300 seconds at 8 kHz).
- FAT32/SDHC and contiguous sound files only; no filesystem writes or SD CRC verification.
- Native USB is unavailable during playback.
- The timing-critical SD player is restricted to the 16 MHz ATmega32U4 reference pinout.

## Credits

MYCA sound project. The RCUL support builds on RC Navy's RC serial and RCUL work. See the individual source headers for authorship and attribution. This SPI branch retains the original `AVR_I2S` project separately.
