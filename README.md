# Tony

A standalone PSG synthesizer jukebox based on the Raspberry Pi Pico.  

Features:

- Hardware sound generation using three AY-3-8910 PSG chips
- VGA output inspired by classic Apple II displays
- Playback of ALF-compatible music files
- SD card storage
- MIDI-to-ALF conversion tools written in Python

![alt text](images/TonyTop1.jpg)

![alt text](images/Tony_lores.jpg)

Tony is a standalone PSG synthesizer jukebox. It can play song files of the **ALF Music Synthesizer** originally developed by ALF Products Inc. for the Apple II in the 1970s, while also recreating the unique visuals that appeared on-screen at the time and outputting them to a VGA display. 

Rather than relying on 6502 processor emulation, the system runs on native code written in C for the RP2040 ARM microcontroller. The sound generation is not simulated via software; instead, it is implemented in hardware using three AY-3-8910 PSG chips—components that remain available today. Leveraging the capabilities of the Raspberry Pi Pico, several modern features—not present in the original systems—have been added. Additionally, a collection of software tools, including a utility to **convert MIDI files into the ALF format**, has been developed in Python.

### Karaoke-style lyrics display  
![alt text](images/Karaoke.gif)

### Python tool  
![alt text](images/tonysorgan.png)

## Acknowledgments
Tony's sound engine is an original C implementation, but its overall architecture, data structures, and processing model were heavily influenced by the synthesizer software developed by ALF Products Inc. for the Apple II.  
The original ALF software and documentation provided detailed descriptions of the file format, program structure, algorithms, and source code listings that served as an important reference during development.  
As I examined ALF's design in detail, I was deeply impressed by the numerous software techniques employed to extract the maximum possible performance from the limited hardware available at the time. Exploring these brilliant, striking ideas was a truly enjoyable experience.

Without "Apple II-VGA" and "no-OS-FatFS-SD-SDIO-SPI-RPi-Pico," this project would likely still be nothing more than a concept. I am grateful that all the necessary conditions came together, allowing me to realize a project I have long wanted to undertake.
And, of course, I must also thank Tony Walloch for the wonderful ALF song data—which certainly should not remain buried and forgotten—that first inspired me to pursue this.
I would like to dedicate this project to him, someone I have never actually met.

## Hardware

The circuit board measures approximately **150mm × 120mm**, and it is powered via the USB cable connected to the Pico.
Since this project—including the PSG—utilizes classic components, sourcing parts might be a bit involved; however, the component count is low and the circuit itself is straightforward, making it not particularly difficult to build. It’s also a great opportunity to put those vintage op-amps currently sitting idle in your parts bin to good use. Further details can be found in the manual located in the [`docs`](docs) folder.

## Preparing ALF files

If you still have song data from the original ALF system (I still had some myself), you can play it in Tony simply by changing the file extension to `.ALF`.

ALF music files were originally created for the Apple II. If you still have any, they may be stored inside disk images (such as `.po` or `.dsk` files) or compressed `.shk` archives, as is common with software preserved in retrocomputing archives.

Tony does not support loading these disk images or archives directly. You will need to extract the files first, using a tool such as `CiderPress`.

Due to the way these files were stored on the Apple II, ALF music data may be saved as Integer BASIC programs rather than as binary files. When extracting files from a disk image, make sure that format conversion is disabled.

An option such as "Convert to non-Apple II formats" might seem appropriate, but enabling it can cause the music data to be interpreted as a BASIC program, producing output that is unusable as an ALF music file.

Even if you don't have an ALF file, the Python tool provided with this project can convert your own MIDI files to the ALF format.

All sample pieces are compositions by Antonio Vivaldi (public domain), converted into ALF format by me.
Please note that this project does not distribute any original ALF software or music files, including music collections published by ALF.
Please respect the applicable copyrights and only obtain or use music files from sources where you are authorized to do so.

## Additional Resources

The [`docs`](docs) contains documentation for Tony, as well a brief guide that includes information I gathered and discovered regarding the ALF format. It also explains the extensions that I have added to the ALF format.

The original ALF Music Synthesizer owner's manual is available on the Internet Archive:

[ALF Music Synthesizer Owner's Manual](https://archive.org/details/ALF_Music_Synthesizer_Owners_Manual)

## License

This project consists of software, hardware, and documentation, each released under its own license:

Firmware and Python tools: [MIT License](LICENSE)  
Hardware design: [CERN-OHL-P-2.0](LICENSE-HW)  
Documentation: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)  

Copyright (c) 2026 Masato Negishi

### Third party licenses

This project uses the following open-source software:

* Raspberry Pi Pico SDK
  - License: BSD 3-Clause License
  - https://github.com/raspberrypi/pico-sdk

* TinyUSB
  - License: MIT License
  - https://github.com/hathach/tinyusb

* AppleIIVGA by Mark Aikens
  - License: MIT License
  - https://github.com/markadev/AppleII-VGA
  - Modified source files are included in this project (Additional copyright notices have been added).

* no-OS-FatFS-SD-SDIO-SPI-RPi-Pico by Carl John Kugler III
  - License: Apache-2.0
  - https://github.com/carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico
  - Included as a Git submodule in lib/no-OS-FatFS/. The original LICENSE file is retained in the submodule.
  - hw_config.c is based on the original example and has been modified for this project.

* FatFs by ChaN
  - License: FatFs License (BSD-style)
  - http://elm-chan.org/fsw/ff/
  - Included via `no-OS-FatFS-SD-SDIO-SPI-RPi-Pico`. Original copyright notices in the source files and license terms are retained.

The licenses of third-party components are available in the
THIRD_PARTY_LICENSES directory and/or in their original source directories.