# Borealis

> [!TIP]
> Please consider [buying me a coffee](https://ko-fi.com/nyabsi). These things, they take time.

An open source application firmware for Atmel ATSAMG55 Processor.

> Thanks, Valve <3

> [!NOTE]
> Some of the functionality of Borealis relies on Aurora (**POWER SAVING WILL NOT WORK WITHOUT Aurora**) which is separate project. You can download as such pre-built [here](https://github.com/Nyabsi/Borealis/releases/tag/v0.0.1-fpga) for now, the release will be released at separate time in near future.

## Installing
 
The recommended way to install Borealis is with EOZ Toolbox. To install it manually instead, see [Flashing](#flashing).

## Supported devices

> [!CAUTION]
> Only the devices marked as tested are guaranteed to work. Other devices are not, devices specifically not mentioned in the list i.e., Vive Tracker (1.0) or Vive Controller (1.0) are **NOT** supported and will not work.

| Product | Maker | Type | Tested |
| --- | --- | --- | :---: |
| Tundra Tracker | Tundra Labs | Tracker | ✅ |
| eteeTracker SteamVR | TG0 | Tracker | ❌ |
| FlipVR | Shiftall | Controller | ❌ |
| GripVR | Shiftall | Controller | ❌ |
| VIVE Tracker (2018) | HTC | Tracker | ✅ |
| VIVE Tracker 3.0 | HTC | Tracker | ✅ |
| VIVE Controller (2018) | HTC | Controller | ❌ |
| Index Controller | Valve | Controller | ✅ |

## Building

The development environment is a container. You need Linux (or WSL2 on Windows) with **Docker** or
**Podman**.

1. Get the source:

   ```sh
   git clone <repository URL>
   ```

2. Switch the build environment on:

   ```sh
   source env.sh
   ```

   The first time, this builds the container image and downloads the compiler (about 210 MB).
   Your prompt starts with `(borealis)` while it is on.

3. Build for the board of your device:

   ```sh
   make BOARD_TYPE=<board>
   ```

   Allowed board types are [tl448k6d](https://tundra-labs.com/products/tl448k6d-vr-system-in-package-for-steamvr-tracking), `vive_tracker`, `vive_tracker_ver3`, `vive_controller_pro` and `index_controller`. By default, `make` compiles for `tl448k6d`.

   You can find the build at `build/firmware.fw` for `tl448k6d` and `build-<board>/firmware.fw` for the other boards.

4. Switch the environment off again when you are done:

   ```sh
   source env.sh
   ```

## Flashing

> [!WARNING]
> Unplug all other SteamVR devices first, and keep a copy of the original firmware.

1. Close SteamVR completely.
2. Plug the tracker in with its USB cable.
3. Reboot the tracker into the bootloader using Valve's update tool, which comes with SteamVR:

   **Linux**
   ```sh
   STEAMVR=~/.local/share/Steam/steamapps/common/SteamVR
   export LD_LIBRARY_PATH=$STEAMVR/bin/linux64
   $STEAMVR/tools/lighthouse/bin/linux64/lighthouse_watchman_update -bw3
   ```

   **Windows**
   ```bat
   "C:\Program Files (x86)\Steam\steamapps\common\SteamVR\tools\lighthouse\bin\win32\lighthouse_watchman_update.exe" -bw3
   ```

4. Flash the firmware. For a board other than `tl448k6d`, give its file from [Building](#building) in place of `build/firmware.fw`:

   **Linux**
   ```sh
   $STEAMVR/tools/lighthouse/bin/linux64/lighthouse_watchman_update -mw3 --via-bootloader --force-update --target=application build/firmware.fw
   ```

   **Windows**
   ```bat
   "C:\Program Files (x86)\Steam\steamapps\common\SteamVR\tools\lighthouse\bin\win32\lighthouse_watchman_update.exe" -mw3 --via-bootloader --force-update --target=application build\firmware.fw
   ```

5. Wait for "Successfully updated firmware". The tracker restarts on its own.


> [!TIP]
> If you're attempting to flash Aurora, set the target to `ice40` instead of `application`

## License

This software is licensed under the Mozilla Public License 2.0 (MPL-2.0), see [LICENSE](LICENSE) for more details.

## Disclaimer
 
Borealis is an independent project and is not affiliated with, endorsed by or sponsored by Valve Corporation, HTC Corporation, Tundra Labs or any other company referenced in this document. It does not incorporate any source code or intellectual property belonging to these companies. All product names, trademarks and registered trademarks are the property of their respective owners and are used for identification purposes only.
