# Utsyn

**Et vindu mot det neste døgnet**, for Waveshare ESP32-S3-RLCD-4.2.

![Skjermen en ettermiddag i desember](docs/images/hero.png)

Tida går fra venstre mot høyre. Hytta er nå, og høyre kant er samme tid i morgen. Alt står der det kommer til å skje:

- **Åsen** er temperaturen. Varmeste og kaldeste time er merket som topper på et kart. Der det fryser, er lia hvit.
- **Himmelen** er dagslyset der du bor, med sola og månen på plass.
- **Regn og snø** faller ved den timen de er ventet. De beveger seg bare mens det faktisk regner eller snør.
- **Toget** ruller mot hytta, åtte piksler i minuttet.
- **Den tykke delen av linjalen** er de fire billigste strømtimene.
- **Linja nederst** sier det ene som er verdt å vite nå. Er det ingenting, står det når sola går ned.

## Knappene

- **KEY** (midterst): dagen i tall. Hold i 2 sekunder for innstillinger, i 8 sekunder for å sette opp Wi-Fi på nytt.
- **BOOT**: fjern linja, eller gå tilbake.

## Komme i gang

1. [Ta en kopi av det som ligger på kortet](docs/recovery.md) hvis du vil kunne gå tilbake.
2. Installer fra [prosjektsiden](https://zappyemil.github.io/utsyn/) i Chrome eller Edge, eller med `esptool --chip esp32s3 write-flash 0 utsyn-1.0.0-rc.1-full.bin`.
3. Skann QR-koden på skjermen, velg Wi-Fi og skriv hvor du bor.
4. Hold KEY i to sekunder for å legge til reisevei, prisområde og ting på hjemmenettet som alltid skal svare.

Resten av dokumentasjonen er på engelsk: [README](README.md), [API og Home Assistant](docs/api.md), [personvern og sikkerhet](docs/privacy.md).
