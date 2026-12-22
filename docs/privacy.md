# Privacy and security

## What leaves your home

The board has no server of its own to report to. It asks these, over HTTPS with certificates checked:

| Service | When | It learns |
| --- | --- | --- |
| Open-Meteo | Once to find your town, then every 20 minutes | The name you typed, later the coordinates of the town |
| MET Norway | Every 30 minutes, in Norway | The coordinates of the town |
| Entur | Every minute in your commute hours, otherwise every half hour. Only if you add stops | The two stops |
| Price services | A few times a day, only if you choose an area | The price area |
| NOAA | Every 3 hours, north of 45° or south of −45° | Nothing about you |
| pool.ntp.org | For the clock | Nothing about you |

All of them see your public IP address, as every website does. The board calls itself `utsyn/VERSION (ESP32-S3-RLCD-4.2)`. The town is as precise as it gets: there is no location service, and the microphones on the board are never switched on.

The list of things to watch at home stays at home. It is only used from the board itself.

## On your network

- Settings only answer while the six-digit code is on the panel, for ten minutes after someone has held the button, and close after ten wrong guesses.
- Notes and screenshots need the token.
- Traffic to the board is plain HTTP. Someone who can listen on your Wi-Fi can read it. Do not forward the board to the internet.
- During setup the board runs its own WPA2 network. The password is new each time and is shown only on the panel.

## On the board

Wi-Fi password, token and settings are stored without encryption. Someone holding the board can read them over USB. Erase it before you give it away ([how](recovery.md#setup-starts-again)).

Updates are not signed. Installing one takes the code on the panel, so it takes someone in the room. A file for another project or chip, or a damaged one, is refused.

## Found something?

Use *Report a vulnerability* under the repository's Security tab rather than a public issue.
