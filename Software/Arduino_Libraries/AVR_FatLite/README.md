# AVR_FatLite

**A small, read-only FAT32 library for memory-constrained AVR microcontrollers.**

![Version](https://img.shields.io/badge/version-0.1.12-blue)
![Filesystem](https://img.shields.io/badge/filesystem-FAT32-green)
![Storage](https://img.shields.io/badge/storage-SDHC%20%2F%20SPI-lightgrey)

AVR_FatLite was developed for the [AVR_I2S_SPI](../AVR_I2S_SPI/) sound project, where a 16 MHz ATmega32U4 must read audio from an SD card while meeting strict real-time deadlines. Rather than implementing a complete SD filesystem, it provides the small set of read-only operations required by embedded applications and a dedicated, low-overhead audio streaming layer.

## Features

- Read-only FAT32 access with 512-byte logical sectors.
- Direct FAT32 volumes and conventional MBR FAT32 partitions (types `0x0B` and `0x0C`).
- Nested directories, short FAT 8.3 filenames, directory enumeration, file reads and seeking.
- Independent file cursors sharing a single 512-byte sector cache.
- SDHC SPI initialization and sector-addressed reads.
- General WAV metadata inspection and a compact parser for the project's IMA ADPCM format.
- Contiguous-file verification before real-time playback.
- A dedicated non-blocking-in-the-audio-sense streaming state machine with a 256-byte ring buffer.
- An independent SD card and WAV validation sketch.

## How it works

The library separates storage access, filesystem interpretation and real-time streaming into three layers:

```mermaid
flowchart TD
    SD[SDHC card] --> SPI[AVR_SD_SPI: sector transport]
    SPI --> FAT[AVR_FatLite: FAT32 and shared cache]
    FAT --> MAP[Validate WAV and contiguous allocation]
    MAP --> STREAM[AVR_SD_Stream: sector descriptors]
    SD -->|CMD17, hardware SPI| STREAM
    STREAM --> RING[256-byte ring buffer]
    RING --> AUDIO[AVR_I2S_SPI: ADPCM decoder]
```

### 1. SD card transport — `AVR_SD_SPI`

The card is initialized in SPI mode at 250 kHz. The driver uses CMD0, CMD8, CMD55/ACMD41 with the high-capacity request, and CMD58 to check the card's operating conditions and block-addressing capability.

Normal sector reads use CMD17 and a logical block address (LBA), not a byte address. The driver receives a 512-byte sector and consumes its two CRC bytes. The CRC is not verified in this version. Initialization and ordinary reads are blocking operations and must take place outside the time-critical audio routine.

The example project configures the SD clock to 8 MHz. The generic `AVR_SD_SPI` constructor also accepts a different read clock and chip-select pin; the real-time streaming layer has its own fixed hardware configuration.

### 2. Filesystem — `AVR_FatLite`

The filesystem reads the boot sector (or locates a FAT32 partition in the MBR), checks the FAT32 geometry and calculates the locations of the FAT, root directory and data area. Cluster-to-sector translation uses shifts because the number of sectors per cluster is a power of two.

Each open file keeps its own position, current cluster and cluster index. All files share one 512-byte sector cache instead of allocating a sector buffer for every open file. Ordinary file access follows the FAT chain as necessary, including fragmented files. Seeking backwards can require restarting the cluster walk from the first cluster.

The directory scanner skips deleted entries, volume labels and long-filename entries. Applications work with the actual short 8.3 names stored on the card. Directory visitor callbacks must not re-enter the filesystem because they share its cache.

A sector-reader callback decouples the filesystem from the SD driver, which also makes the FAT layer testable using disk images on a PC.

### 3. Preparing audio — `AVR_SD_Stream`

Real-time audio is a different problem from ordinary file reading: a FAT lookup or a blocking SD read could interrupt the audio waveform.

Before playback, the stream checks the WAV metadata and walks the required FAT cluster links with `contiguous()`. Each successive allocated cluster must immediately follow the previous cluster. A fragmented WAV is rejected rather than played using an incorrect sector address.

The stream then stores a compact descriptor for each engine phase, containing the first data sector, sector count, valid sample count and first/last sector byte boundaries. There are three descriptors for startup, idle and shutdown; the same storage is reused for a single auxiliary clip.

This replaced the earlier 48-entry run map (240 bytes of sector addresses and run lengths). No full file or decoded waveform needs to be loaded into SRAM.

### 4. Streaming during playback

After pre-filling the ring buffer with audio stopped, `pump()` performs bounded steps of a CMD17 read: command bytes, response, data token, data bytes, CRC bytes and chip-select release. A call transfers at most two SPI bytes; it does not wait in a loop for the card's data token, call the FAT layer or use `millis()`.

The hardware SPI transfer itself is synchronous. The ring uses 8-bit read/write indices and has 255 bytes of usable capacity. The producer stops clocking payload bytes when the ring is full. Only valid compressed audio bytes enter the ring; file headers and unused trailing bytes are skipped.

Once an audio file has been mapped, advancing to the next physical sector requires only incrementing the sector address. The producer also manages the STA → IDL loop → STP sequence, including the boundary at which a requested stop becomes effective.

The real-time AVR implementation is specialized for the ATmega32U4, D9/PB5 SD chip select and 8 MHz hardware SPI. It is not a general-purpose background SD driver, and the same SPI bus must not be used by unrelated code during playback.

## Installation and wiring

Install `AVR_FatLite` as an Arduino library. For the audio application, install `AVR_I2S_SPI` as well. The reference board is an Arduino Pro Micro (ATmega32U4, 5 V / 16 MHz).

| Pro Micro pin | Signal | AVR pin |
| --- | --- | --- |
| D9 | SD CS | PB5 |
| D14 | MISO | PB3 |
| D15 | SCK | PB1 |
| D16 | MOSI | PB2 |
| D8 | Reserved FRAM CS, kept HIGH | PB4 |
| GND | Common ground | — |

**Electrical note:** a bare microSD card uses 3.3 V power and logic. Use a suitable regulator and level adaptation, or a module explicitly compatible with your board. A common ground is required. The optional FRAM is not needed for this project.

### Prepare the card

1. Use a small SDHC card; 4–8 GB is recommended for this project.
2. Back up its contents and format it as FAT32 with [SD Memory Card Formatter](https://www.sdcard.org/downloads/formatter/). A quick format is sufficient.
3. Copy the contents of `SD_CONTENT` (or your own `ENGINES` and `AUXILIAR` folders) to the root of the freshly formatted card, preferably in one sequential copy operation.
4. Safely eject the card and run `SD_WAV_Check` on the target board.

A fresh format and sequential copy encourage contiguous allocation but do not guarantee it. Replacing individual files can introduce fragmentation. If necessary, inspect individual files using [WinContig](https://www.mdtzone.it/sw/wincontig/en/). Avoid unnecessary repeated defragmentation of flash media; backing up, reformatting and recopying is usually simpler.

> [!IMPORTANT]
> FAT16, SDSC (byte-addressed cards) and exFAT are not supported by this specialized release. SDHC block addressing and FAT32 are required for the sound project. The 8 GB recommendation is a tested project choice, not a hard-coded capacity limit.

## Basic API example

The filesystem can be used without the I2S library. This example opens a WAV, reads its metadata and checks whether its allocation is contiguous. Run it with the audio engine stopped.

```cpp
#include <AVR_FatLite.h>
#include <AVR_SD_SPI.h>

AVR_SD_SPI card(9, 8000000UL);
AVR_FatLite fat(AVR_SD_SPI::readCallback, &card);

void setup() {
  digitalWrite(8, HIGH);
  pinMode(8, OUTPUT);
  Serial.begin(115200);
  while (!Serial) {}

  if (!card.begin() || !fat.mount()) {
    Serial.println(F("SD/FAT32 initialization failed"));
    return;
  }

  AVR_FatLite::File file;
  AVR_FatLite::Wav wav;
  uint32_t firstLba;

  if (!fat.open("/ENGINES/VAPEUR/IDL.WAV", file) ||
      !fat.wavIma8k(file, wav) ||
      !fat.contiguous(file, firstLba)) {
    Serial.print(F("FAT error: "));
    Serial.println((uint8_t)fat.error());
    return;
  }

  Serial.print(F("Samples: "));
  Serial.println(wav.samples);
  Serial.print(F("First file sector: "));
  Serial.println(firstLba);
}

void loop() {}
```

Use a path that actually exists on your card. `firstLba` refers to the first sector of the **file**, not necessarily the start of its WAV data chunk.

| Filesystem method | Purpose |
| --- | --- |
| `mount()` | Mount a supported FAT32 volume. |
| `open(path, file)` | Resolve a short-name path and initialize a file cursor. |
| `list(path, visitor)` | Enumerate short-name directory entries. |
| `read(file, dst, count)` | Read up to `count` bytes; returns actual bytes read. |
| `seek(file, position)` | Set the file position. |
| `sectorAt(file, position, lba)` | Resolve a file byte position to a physical sector. |
| `contiguous(file, firstLba)` | Verify the cluster links required by the file size. |
| `wavInfo(file, wav)` | Inspect supported PCM 8/16-bit or IMA ADPCM WAV metadata. |
| `wavIma8k(file, wav)` | Validate the compact real-time audio profile. |
| `error()` | Retrieve the last filesystem error. |

## Audio file profile

The real-time reader deliberately supports only one compact WAV format:

| Parameter | Value |
| --- | --- |
| Container | RIFF/WAVE |
| Codec | IMA ADPCM (`0x0011`) |
| Channels | 1 (mono) |
| Source sample rate | 8,000 Hz |
| Encoded sample size | 4 bits |
| Block alignment | 1,024 bytes |
| Samples per block | 2,041 |
| `fact` chunk | Required, before `data` |
| Data chunk | Complete ADPCM blocks, up to 1,204,224 bytes |
| Valid samples per clip | Engines: 1–65,535 (~8.19 s); auxiliaries: 1–2,400,000 (300 s) |

The `fmt ` chunk must also precede `data`. The 32-bit `fact` sample count determines the valid portion of the final block. The stream retains a 16-bit block count and the useful sample count in the final block; no large buffer or 32-bit sample counter is needed during playback. Engine preparation retains the original limit. General WAV metadata support does not mean that PCM or arbitrary ADPCM formats can be played by the real-time reader.

## Recommended Arduino example: `SD_WAV_Check`

Open **File → Examples → AVR_FatLite → SD_WAV_Check**. Upload it to the Pro Micro and open the Serial Monitor at 115200 baud. The test begins when the serial connection is ready; send `t` to repeat it.

The checker visits WAV files directly inside the engine subdirectories and `AUXILIAR`. It uses the same compact WAV parser and contiguity test as the audio player, then reads the complete data chunk and checks ADPCM block-header indices. It also checks the mandatory engine phases, auxiliary button names and duplicate button assignments.

Illustrative output:

```text
/ENGINES/VAPEUR/IDL.WAV : OK samples=16000
/AUXILIAR/9_BRUME.WAV : OK samples=12000
/AUXILIAR/10_MOUET.WAV : ERR fragmented file
/AUXILIAR/11_DAUP.WAV : ERR Hz (need 8000)=16000
[CHECK] WAV data OK=2 ERR=2 WARN=0
t: repeat
```

Typical errors include invalid RIFF/WAVE headers, wrong codec, rate, channel count or block size, missing `fact`, excessive duration, malformed data, FAT chain faults and missing files. Unused additional engine WAVs are reported as warnings and checked as well.

The checker is read-only and does not play audio. It does not decode the entire waveform, check SD CRC, measure I2S timing or guarantee good sound quality. Name errors and data checks are independent; `ERR` counts reported problems rather than unique files. The check is limited to the project directories, not an exhaustive filesystem repair tool.

After checking the card, upload the normal sound sketch again. Keeping the checker as an independent example adds **no Flash or SRAM cost** to the normal audio firmware.

## Tests and limitations

The development archive includes host-side C++ tests and Python runners under `tests/`. The recorded V0.4.0 results cover FAT32 images with/without MBR, contiguous and fragmented allocations, one- and 64-sector clusters, independent file reads, WAV metadata, SDHC initialization, byte-for-byte streaming, auxiliary interruption and 64 test cycles across 16 engine sets.

Where the test files are retained, run from the `tests` directory with Python 3 and g++:

```sh
python run_host.py
python run_sdhc.py
python run_check.py
python run_long_aux.py
python run_all_motors.py /path/to/ENGINES_ADPCM_8kHz_V035c.zip
```

These host tests do not establish physical SD latency, AVR instruction timing or binary size. Real hardware testing remains necessary. The current implementation is read-only, has no long-filename API, no filesystem repair or write support, and no simultaneous audio streams. Version 0.1.12 supports five-minute auxiliary files. Host tests exercise the production sample-advancement code, the 65,535/65,536 boundary, complete 300-second tracks, interrupted streaming, and rejection of over-limit and fragmented files.

For the I2S timing, sound control, pinout and console commands, see the [AVR_I2S_SPI README](../AVR_I2S_SPI/README.md).
