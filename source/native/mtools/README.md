# MTools

An iDrive app for the NBT Evo ID6 head unit (built and checked against a 2016 F22, firmware NBTevo_V20153I).
It appears under **My vehicle → MTools** with:

- **Snow on screen**: snow falls over the iDrive screen. It hides itself while a camera view is showing,
  and iDrive is always left as it was when it stops. The choice survives restarts (snow comes back about
  20 seconds after iDrive starts).
- **Car picture**: replaces the My vehicle car picture with your own, or puts the factory picture back.
- **Restart iDrive**: restarts the head unit with the stock command, after a confirmation page.

## Files

| File | What it is |
|---|---|
| `libMTools.so` | The plugin, loaded by iDrive |
| `MTools.manifest`, `MTools.xml`, `MTools_ALL_Texts.zip` | The app description, its pages and its texts |
| `mtools-snow-qnx` | Draws the snow (started and stopped by the plugin) |
| `mtools-picture-qnx` | Installs or restores the car picture (started by the plugin) |

## Install

1. Copy the six files to `/var/opt/hmi/data/ID5/Plugins/MTools/` on the head unit.
2. Make the two programs executable: `chmod 755 mtools-snow-qnx mtools-picture-qnx`.
3. Check that no other app's manifest uses connector id **204**:
   `grep -l '<id>204</id>' /var/opt/hmi/data/ID5/Plugins/*/*.manifest` must print only MTools.
4. Restart iDrive (parked: hold the volume knob about 30 seconds), then open My vehicle → MTools.

Nothing outside the app folder is changed by installing it.

## Car picture

- Put **`mtools-picture.png`** in the root of a USB stick: **378 × 243 pixels, PNG, 8-bit RGBA**
  (transparent background, like the factory pictures).
- Choose **Car picture → Install picture from USB**. The status line says what happened.
- The new picture shows after iDrive restarts (use **Restart iDrive** on the same page).
- The first install saves the factory picture to `/var/opt/hmi/data/ID5/MTools-picture/`.
  **Restore factory picture** puts it back (or uses the head unit's own update copy if that file is gone).

### Crash-loop protection (2026-11-30)

- **Your file is never written as it is.** After the full check it is rewritten into the factory picture's own
  layout (IHDR, pHYs, cHRM, one IDAT at zlib level 9, IEND, the same as the car's factory `id6hero_f22.png`).
  Colour profiles, gamma, text, EXIF and other extras are dropped. The rewrite is checked again and must unpack
  to exactly the same pixels. Otherwise nothing is written (code 23).
- **Automatic restore.** A new picture starts on probation (`MTools-picture/probation`, written before the
  picture). MTools counts every iDrive start and every start that keeps running for a minute. If 3 starts in a row
  stop within a minute, the next start puts the factory picture back by itself and the picture page says so.
  3 healthy starts end the probation. Restore by hand also ends it.
- **Limit:** the automatic restore works only if iDrive gets as far as loading MTools at each start.
- PC tests: `tests/test_png_check.c` (pass a real picture path as an argument to check it too) and
  `tests/test_picture_guard.c`, `tests/test_hero_path.c` (ro/bmw or ro/bmwm, M cars).

The picture is on the head unit's system partition. To change it, the tool makes that partition writable
only for the moment of the write, writes the new file next to the old one and swaps them in one step, checks
the result, and makes the partition read-only again. If the check fails, the factory picture goes back.

## Logs

`/dev/shmem/mtools-snow.log` and `/dev/shmem/mtools-picture.log` (cleared when the head unit restarts).

## Uninstall

1. In MTools: untick **Snow on screen**, and choose **Restore factory picture** if you changed it.
2. Delete `/var/opt/hmi/data/ID5/Plugins/MTools/`, `/var/opt/hmi/data/ID5/MTools-snow.on` and
   `/var/opt/hmi/data/ID5/MTools-picture/`.
3. Restart iDrive.

## Build

`powershell -ExecutionPolicy Bypass -File C:\qnxbuild\MTools\build.ps1` (QNX SDP 6.5; the folder path must
have no spaces). The car's `libAppFramework.A.so` and `libCoreFramework.A.so` go in `frameworks\` (from your
own car; not for redistribution). Output: `out\MTools\`.

## Changes in the installer's copy (review, 2026-11-27)

Built for the ID6 App Installer by `build_mtools.sh` (same compiler settings as `build.ps1`, plus `-lz`).
- **Restart safety:** Restart iDrive is refused while the car picture is being written (or about to be), and a
  picture write is refused while iDrive is restarting.
- **Full picture check** (`src/png_check.h`): besides size and format, every PNG chunk's CRC is checked and the
  picture data is unpacked to exactly 378 × 243 RGBA with valid row filters, so a damaged file is never written.
  PC test: `tests/test_png_check.c` (`gcc -Isrc tests/test_png_check.c -lz`).
- **USB:** besides `/fs/usb0` and `/fs/usb1`, any `/fs/usb*` or `/mnt/umass*` mount is searched.
- **Code 19:** the written picture did not check out and putting the factory picture back also failed.
- **One timer only:** the tick carries a generation number, so a repeated start never doubles it.
- **Labels:** the two text labels are declared `Richtext`, like the other apps' labels.
- Programs started by the plugin also search `/fs/sda0/lib` (where the car lists `libz.so.2`).
- **Installer uninstall:** restores the factory car picture first (MTools stays installed if that fails), removes
  `MTools-snow.on`, and keeps `/var/opt/hmi/data/ID5/MTools-picture/` (the factory backup).
