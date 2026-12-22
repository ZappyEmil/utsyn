# What was tested, and what was not

Version 1.0.0-rc.1, on one ESP32-S3-RLCD-4.2 with a battery, December 2026.

## Tested on the board

| | Result |
| --- | --- |
| Backup, restore and start of the previous firmware | Identical after restore, started with its settings |
| Nine scenes compared with the PC build | Every pixel the same. Where rain or snow falls, only the moving flakes differ |
| Clock, room sensor and battery voltage | Answer. Not compared with instruments |
| First setup over the air | Completed once, by the owner of the board, on a home network |
| Weather, warnings and aurora over real Wi-Fi | Work |
| All seven data jobs against the real services, over TLS | Work, in 0.4 to 2.1 seconds each |
| Settings page in Chrome, with code, unknown place and a new place | Works |
| Access without code or token | Refused |
| Notes: accepted, malformed, too large, withdrawn | Work, or are refused |
| Update over the network, 1.3 MB | 21 seconds, starts from the other half of the flash |
| Update with junk, or a damaged file | Refused, the board keeps running |
| New version that restarts too early | The previous one returns |
| A home server that starts failing | Reported after the second miss |
| Network gone for 70 seconds | Keeps going, recovers by itself |
| 25 minutes with all sources, a request every three seconds | No failed requests, free memory unchanged |
| Time to draw a scene | About 0.3 seconds |

The network tests used the USB network from [building](building.md#on-a-real-board), so they cover everything above Wi-Fi itself.

The board restarted once in the minutes around the first setup, for a reason that was not recorded. It has not been seen again. `status` now tells why the board last started (`start=`): please include it in a report.

## Not tested

- Weeks of use, or Wi-Fi that comes and goes.
- The battery saver, and how long a charge lasts.
- The buttons under a finger. The same code was driven from the USB console.
- Other revisions of the board, and installing from the browser. The page has only been tested up to choosing the port.
- The macOS build: CI covers Linux and Windows so far.

Reports on any of these are very welcome.
