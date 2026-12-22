# Backup and going back

The whole board is one 16 MB flash chip. If you have a copy of it, you can always return to exactly what you had.

**A backup contains your Wi-Fi password and any keys the old firmware stored. Do not share it.**

```sh
pip install esptool
esptool --chip esp32s3 --port PORT read-flash 0 0x1000000 my-board.bin
```

`PORT` is `COM5` or similar on Windows, `/dev/ttyACM0` on Linux and `/dev/cu.usbmodem…` on macOS. Reading takes a few minutes. Check the file against the chip before you trust it:

```sh
esptool --chip esp32s3 --port PORT verify-flash 0 my-board.bin
```

(Firmware that saves something in between will make the check fail at that spot. Read once more in that case.)

To go back:

```sh
esptool --chip esp32s3 --port PORT write-flash 0 my-board.bin
```

This was tried on real hardware before Utsyn was ever installed: read, written back, verified, and the original firmware started with its settings intact.

## The board does not answer

Hold **BOOT**, plug in USB, let go. The chip then waits for esptool whatever is in flash. The part that does this is in read-only memory, so firmware cannot break it.

## A bad update

Updates from the settings page go to the other half of the flash. If the new version crashes or restarts in its first 30 seconds, the previous one comes back by itself.

## Setup starts again

Hold KEY for eight seconds. Wi-Fi is forgotten, the other settings are kept. To remove everything, tokens included:

```sh
esptool --chip esp32s3 --port PORT erase-region 0x9000 0x6000
```
