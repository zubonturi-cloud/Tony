# Build Environment

This project is primarily developed and tested using Raspberry Pi Pico SDK under WSL (Ubuntu) and Visual Studio Code.  
All Python code has been tested using Thonny on Windows.  
In other environments, additional installation or configuration steps beyond those described here may be required.

If you simply wish to assemble and operate Tony, you can do so by flashing the `Tony.uf2` file onto your Raspberry Pi Pico.  
If you need to modify the source code, please refer to the instructions below.

## Windows Subsystem for Linux (WSL)
Even if you do not normally use Linux, installing the Windows Subsystem for Linux (WSL) is simple; by integrating it with Visual Studio Code running on Windows, you can set up a comfortable development environment with minimal effort.

With WSL, you can install a full-fledged Ubuntu terminal environment on your Windows machine in just a few minutes.  
[How to install Linux on Windows using WSL](https://learn.microsoft.com/en-us/windows/wsl/install)

By accessing this environment via the VS Code WSL extension, you can leverage a fast, organized Linux development setup while retaining the familiar user experience of Windows.  
[Get started using Visual Studio Code with Windows Subsystem for Linux](https://learn.microsoft.com/en-us/windows/wsl/tutorials/wsl-vscode)

## Install development packages
Install the basic development tools and the ARM GCC toolchain required to build Raspberry Pi Pico projects.

```shell
sudo apt update
sudo apt install -y build-essential git cmake gcc-arm-none-eabi
```
This package installs the complete ARM embedded toolchain, including:

* arm-none-eabi-gcc
* arm-none-eabi-g++
* arm-none-eabi-objcopy
* arm-none-eabi-size

## Pico SDK
The Raspberry Pi Pico SDK is required to build C/C++ applications for RP2040 and RP2350 microcontrollers.  
In addition, you must download and update the Git submodules (external dependency libraries).

```shell
git clone https://github.com/raspberrypi/pico-sdk.git ~/pico-sdk
git -C ~/pico-sdk submodule update --init
export PICO_SDK_PATH=~/pico-sdk
```
The PICO_SDK_PATH environment variable must be set before running CMake.  If the variable is not defined, CMake will report that the Pico SDK cannot be found.  
It is convenient to set this environment variable permanently using the following steps.

```shell
echo 'export PICO_SDK_PATH=$HOME/pico-sdk' >> ~/.bashrc
source ~/.bashrc
```
This project does not use the Pico W networking stack, so recursive submodule initialization is not required.  
For Pico W projects that use Wi-Fi or Bluetooth, initialize all submodules with:
```shell
git -C ~/pico-sdk submodule update --init --recursive
```

## picotool
picotool is not required for this project, and the generated UF2 file can be copied directly to the Pico device from Windows Explorer.

However, the Pico SDK expects it to be available. It may display warnings and automatically download picotool during the build process if it is not already installed.  
To avoid this, you may wish to install picotool in advance.
The following steps outline how to download the source code from GitHub, compile it, and install it.

```shell
sudo apt install -y pkg-config libusb-1.0-0-dev

git clone https://github.com/raspberrypi/picotool.git ~/picotool
cd ~/picotool

git submodule update --init

mkdir build
cd build

cmake ..
make -j$(nproc)

sudo make install
```

## Cloning the project
Follow the steps below to bring this project to your local machine.
```shell
git clone --recursive https://github.com/zubonturi-cloud/Tony.git ~/Tony
```

### FatFS Library
To enable autonomous performance—independent of control from a PC—an SD card is used to store song data. The FatFS library is required for this purpose.  
The --recursive option should also copy submodules, but if you happen to forget it, you can add them individually.
In the project directory, register the following submodule:
```shell
cd ~/Tony/pico
git submodule add https://github.com/carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico.git lib/no-OS-FatFS
```

## Build the firmware
At this point, you are ready to build the target firmware.  
```shell
cd ~/Tony/pico
mkdir build
cd build
cmake -DTONY_MODEL=SANTA_ANA -DCMAKE_BUILD_TYPE=Release ..
make
$ ls *uf2
...
tony.uf2
```
## Install the firmware
If you are using WSL on Windows, the easiest way to flash firmware onto the Pico is as follows:

1. Connect the cable while holding down the BOOTSEL button on the Pico module. Your computer will recognize the Pico as a new removable drive.

2. In Windows Explorer, navigate to the `> Linux > Ubuntu > home` directory, then open your user directory and go to `> Tony > pico > build`. You will find the built `tony.uf2` file there. (Or type UNC paths in the address bar, `\\wsl.localhost\Ubuntu\home\<Username>\Tony\pico\build`)

3. Drag and drop the `tony.uf2` file onto the Pico; it will be automatically written to the device, and the program will begin execution.

### Alternative methods

Advanced users may prefer to use picotool together with USB pass-through under WSL for command-line firmware deployment. This configuration requires additional setup and is outside the scope of this document.

References:
- [Microsoft Learn: Connect USB devices to WSL](https://learn.microsoft.com/en-us/windows/wsl/connect-usb)
- [usbipd-win: Automation](https://github.com/dorssel/usbipd-win/wiki/Automation)
- [Raspberry Pi Pico SDK Runtime](https://www.raspberrypi.com/documentation/pico-sdk/runtime.html)
- [Raspberry Pi picotool](https://github.com/raspberrypi/picotool)


