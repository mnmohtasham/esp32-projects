# XIAO ESP32S3 Sense Voice Recorder

A serial-controlled, dual-core voice recorder for the **Seeed Studio XIAO ESP32S3 Sense**. This project utilizes the onboard PDM microphone to capture audio and saves standard `.wav` files directly to a microSD card. It is designed and optimized specifically for **ESP32 Arduino Board Package v3.x** using the modern `ESP_I2S.h` library.

---

## Features

* **Dual-Core Architecture (FreeRTOS):** 
  * **Core 0** is dedicated solely to high-priority I2S microphone reading.
  * **Core 1** handles serial interface commands and writes raw audio blocks to the SD card.
* **Double Buffering:** Uses a 32 KB FreeRTOS RAM queue between cores to mitigate SD card write latency and prevent audio stutter or dropped samples.
* **Auto-Save Protection:** Automatically updates the `.wav` header and flushes data to the physical SD card every 3 seconds, protecting your recording against unexpected power loss.
* **Serial CLI Control:** Simple text commands (`start` and `stop`) sent via any serial terminal/monitor control the recording state.
* **Standard Audio Format:** Records at **16 kHz, 16-bit Mono PCM** (standard wideband speech format), outputting fully playable WAV files directly to the SD card.

---

## Hardware Requirements

1. **XIAO ESP32S3 Sense** (Main board + Sense expansion board with microphone and SD slot).
2. **MicroSD Card** (Up to 64GB supported, must be formatted to FAT32 with an MBR partition table).

> ⚠️ **Important Hardware Note:** Ensure the expansion board is snapped firmly into the main board. If the boards are slightly misaligned, the SD card may initialize, but the microphone's I2S pins will not connect, resulting in silent recordings.

---

## SD Card Preparation (Ubuntu / Linux)

By default, 64GB cards are formatted in `exFAT` with `GPT` partitioning, which the standard Arduino `SD.h` library does not support. You must format it to **FAT32** with an **MBR (Master Boot Record)** partition table.

### Using GNOME Disks (Graphical GUI)
1. Insert the microSD card into your computer.
2. Open the **Disks** utility.
3. Select your microSD card from the left panel. **Verify the size (~58-64 GB) to ensure you have the correct drive selected.**
4. Click the three vertical dots (menu icon) at the top-right and select **Format Disk...**
5. Under Partitioning, choose **Compatible with all systems and devices (MBR / DOS)** and format the disk.
6. Create a new partition, set the format to **FAT**, and click Create.

### Using Terminal
1. Open terminal and identify your card's device node (e.g., `/dev/sdb1`):
   ```bash
   lsblk
   ```

Unmount the card:
```Bash
sudo umount /dev/sdb1
```
Format the volume:
```
Bash
sudo mkfs.fat -F 32 -n ESP32SD /dev/sdb1
```
Software Setup
Prerequisites
|Arduino IDE (or VS Code with PlatformIO)
|ESP32 Board Package version 3.0.0 or higher. If you are on an older core, update via Tools > Board > Boards Manager > esp32.

Required Libraries
|SPI.h (Built-in)
|SD.h (Built-in)
|FS.h (Built-in)
|ESP_I2S.h (Built-in to ESP32 Core v3.x)

How to Use
Insert your formatted FAT32 microSD card into the Sense expansion board.
Connect the XIAO ESP32S3 to your computer via USB.
Open the Serial Monitor in the Arduino IDE and set the speed to 115200 baud.
Set the line ending dropdown in the Serial Monitor to Both NL & CR or Newline.
You should see the boot message:
```
Text
✅ SD Card Mounted successfully.
✅ I2S PDM RX Initialized successfully.
✅ SYSTEM READY - DUAL CORE MODE (v3.x)
Type 'start' to begin recording.
Type 'stop' to end recording and save.
```
To Record: Type start into the Serial Monitor input bar and hit Enter. The board will output:
▶️ Started recording to: /rec_001.wav
To Stop: Type stop and hit Enter. The board will finalize the header and close the file:
```
Text
⏹️ Recording stopped and safely saved!
```
Remove the card, insert it into your computer, and open /rec_001.wav with VLC, Audacity, or any media player.
Technical Architecture
This diagram illustrates how data flows between the two processing cores of the ESP32-S3:
```
code

[ Core 0 ]                                        [ Core 1 ]
  │                                                  │
  ▼                                                  ▼
I2S Mic RX ──► [ 32KB FreeRTOS Queue ] ──► Writes to SD (background)
                                        ──► Handles Serial commands ('start' / 'stop')
```
Because Core 0's task only reads from the I2S hardware registers and pushes to RAM, it is immune to the file writing blockages that happen when the physical SD card is flushing data.
