# Instructions for building and flashing

### Install the toolchains
```
sudo apt install cmake gcc-arm-none-eabi libnewlib-arm-none-eabi build-essential git python3
git clone -b 2.1.1 https://github.com/raspberrypi/pico-sdk.git ~/pico-sdk
cd ~/pico-sdk && git submodule update --init   # includes TinyUSB, needed for USB serial
```

### Build the Image

```
cd firmware/c
export PICO_SDK_PATH=~/pico-sdk
cmake -S . -B build -DPICO_BOARD=seeed_xiao_rp2040
cmake --build build -j
```

### Flashing the image

#### Copy manually
1. Hold the BOOT button while plugging into usb
2. Check to see where the xiao 2040 is mounted. Probably under /media/$USER/RPI-RP2/
3. Copy over picoemp.uf2


#### Picotool
Install with 
```
sudo apt install picotool
```
Then run with:
```
sudo picotool load -x firmware/c/build/picoemp.uf2 -f
```


For rebuilds:

```
cd ~/pico-sdk && git submodule update --init 
cd friendchip-shouter/firmware/c
export PICO_SDK_PATH=~/pico-sdk
cmake -S . -B build -DPICO_BOARD=seeed_xiao_rp2040
cmake --build build -j

then copy

```