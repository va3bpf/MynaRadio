<p align="center"><img src="docs/logo/banner.png" alt="Myna"></p>

# Myna

[中文](README.md) · [Screenshots](#screenshots) · [Installing](#installing) · [Keys](#keys) · [Questions](#questions) · [Support Myna](#support-myna)

**An analogue handheld learns to speak digital.** Myna is replacement firmware for the BT-9000, the same hardware as the Radtel
RT-950 Pro, with programming software that runs in the browser. A myna is a bird that learns to talk; this radio left the factory
knowing only FM, and now it has seven digital voice modes.

The vocoders and protocols come from [OpenDMR](https://github.com/va3bpf/OpenDMR), by the same author.

## Features

- **Voice, receive and transmit:** NFM, FM, DMR, P25, YSF, NXDN48, NXDN96, D-STAR, M17, AM, USB, LSB
- **Three channels on one screen:** A is the main one, B has its own PTT, C stands by; one key moves them round
- **Who is calling:** callsign, name and country, from an ID list stored in the radio
- **Broadcast radio:** FM with station names and text, long, medium and short wave. LSB and USB there need an SSB patch for the SI4732, which does not come with Myna: download [patch_init.h](https://github.com/pu2clr/SI4735/blob/master/src/patch_init.h) (**Download raw file**) and open it in the programming software, page **Radio stations**
- **APRS:** the stations heard, their distance and bearing; your position sent by PTT or at an interval (off by default)
- **Amateur satellites:** passes of 17 satellites, their track across the sky, Doppler correction
- **GPS, clock, spectrum, scanning, CTCSS, zones, contacts**
- **Programming software:** opens in Chrome or Edge; flashing, channels and languages are all in it
- **English and Chinese**, and [other languages are welcome](languages/README.md)

## Screenshots

<p align="center">
  <img src="docs/images/en/channel.png" width="23%" alt="Channel">
  <img src="docs/images/en/vfo.png" width="23%" alt="VFO">
  <img src="docs/images/en/call.png" width="23%" alt="A call">
  <img src="docs/images/en/transmit.png" width="23%" alt="Transmitting">
</p>
<p align="center">
  <img src="docs/images/en/menu.png" width="23%" alt="Menu">
  <img src="docs/images/en/scope.png" width="23%" alt="Spectrum">
  <img src="docs/images/en/gps.png" width="23%" alt="GPS">
  <img src="docs/images/en/radio.png" width="23%" alt="Broadcast radio">
</p>
<p align="center">
  <img src="docs/images/en/aprs.png" width="23%" alt="APRS stations">
  <img src="docs/images/en/aprs-station.png" width="23%" alt="One APRS station">
  <img src="docs/images/en/satellites.png" width="23%" alt="Satellite passes">
  <img src="docs/images/en/satellite.png" width="23%" alt="Following a satellite">
</p>

The programming software:

<p align="center"><img src="docs/images/en/cps.png" width="94%" alt="Programming software"></p>

<sub>The radio's screens are drawn on a PC by the firmware's own drawing code, with made-up contents.</sub>

## Installing

**You need** a programming cable with its driver, Chrome or Edge, and a charged radio. There is no other software to install.

1. **Download** the latest `Myna-….zip` from [Releases](../../releases) and unpack all of it.
2. **Open the programming software:** connect the cable and open `cps/index.html` from the package in Chrome or Edge.
3. **Flash:** choose **Firmware**, open the `.btf` file in the folder `firmware`, press **Flash** and choose the cable's port. The
   first time, switch the radio off and on when it says so; that takes about a minute, later updates about 10 seconds.
4. **Set it up:** press **Connect**, type your callsign and DMR ID under **My station**, add your channels and press **Write to
   radio**. Fonts for names in other alphabets are under **Languages and fonts**.

The [installation guide](docs/install.en.md) has every step; it is in the package too.

> ⚠️ **Before you flash**
>
> - This is experimental firmware, at your own risk. Transmitting needs a licence; follow the rules of your country.
> - **The channels and settings of the stock firmware will be lost.** If you may want to go back, back up the whole SPI flash with
>   another tool first.
> - The radio's calibration and the stock bootloader are never written. If flashing breaks off, switch the radio off and on and
>   flash again.

## Limits for now

- It transmits with about 50 mW, on 144–148 and 430–450 MHz only; transmitting on 2 m has not been tested yet
- DMR repeaters can be received, but not yet transmitted through
- The digital modes were tested on the bench, not yet in contacts with other makes of radio
- APRS and satellites have not been tried on the air yet
- Not there yet: listening on the three channels in turn, DCS, Bluetooth audio

Try it, and tell us in [Issues](../../issues) how it went.

## Programming software

Channels, zones, contacts, your station, APRS and broadcast stations are edited here; **Write to radio** makes it so. It also

- reads and writes CSV files, and reads those of CHIRP, OpenGD77 and OpenDMR
- installs the ID list, which shows a caller's callsign, name and country
- installs languages and fonts, and renews satellite orbits
- flashes firmware, and backs up and restores the radio's whole memory

## Keys

| Key | On the main screen |
|---|---|
| Digits | VFO: type a frequency; `1455` and OK is 145.500. A memory channel keeps its frequency: press V/M for the VFO first |
| Up, down | VFO: choose receive or transmit. Memory: change the channel |
| Knob | VFO: one step. Memory: change the channel |
| OK | System menu; held 0.6 s, edit the channel |
| Left / right | Last heard / spectrum |
| A/B/C | Moves the three channels round: B to A, C to B, A to C |
| V/M | Frequency or memory |
| `*` or side key 1 | Monitor |
| `#` | Mute |
| Side key 2 | Scan; any key stops it |
| PTT A, external PTT / PTT B | Transmit on A / on B. C never transmits |

Menu → Tools:

| Page | Keys (Back leaves) |
|---|---|
| Radio | Knob tunes, left/right seeks, up/down goes through stored stations, V/M changes the band (held: back), side key 1 changes AM/LSB/USB, side key 2 scans, OK changes the part below, holding OK opens step, bandwidth and more, digits type a frequency, `*` stores or deletes |
| APRS | Up/down chooses a station, OK shows it, left/right changes the frequency, V/M sets the interval, `*` lets you hear the tones, PTT sends your position |
| Satellites | Up/down chooses, OK opens. Then left/right changes the pair of frequencies, PTT sends on the uplink, PTT B sends the arming tone |

## Questions

- **"Connect" gets no answer:** is the radio on, the cable pushed in all the way, other programming software closed? A radio that
  still has stock firmware cannot connect; go straight to **Firmware**.
- **No port to choose:** install the cable's driver, and use Chrome or Edge. Firefox and Safari cannot do it.
- **Flashing broke off and the radio does not start:** it is not broken. Connect the cable, flash again under **Firmware**, and
  switch the radio off and on when it says so.
- **APRS and satellites say the place is not known:** wait outdoors for GPS, or type your locator in the radio's Station menu.
- **Satellite times are off:** orbits age. Renew them every week or two on the **Satellites** page.
- **The clock is lost when the radio is off:** it has no clock battery. GPS sets the time as soon as it hears satellites.

## Support Myna

Myna is free and made in spare time; developing and testing it takes a lot of time and AI tool fees. If it is useful to you, a
donation helps keep it maintained and growing. OpenDMR has the same author and shares these pages, so they carry its name.

<a href="https://ko-fi.com/opendmr"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support on Ko-fi"></a>

- **Ko-fi** (cards and more): <https://ko-fi.com/opendmr>
- **PayPal** (PayPal balance, no card needed): <https://paypal.me/va3bpf>
- **WeChat** (appreciation code below)

<p align="center"><img src="docs/donate/wechat.jpg" width="240" alt="WeChat appreciation code"></p>

## Taking part

[Translating](languages/README.md) needs no programming.

## Licence

Use, change and share it if you keep the notices; **commercial use needs the author's written permission**: see [LICENSE](LICENSE).
Parts by others keep their own licences: see [NOTICE](NOTICE) and `licenses/`. AMBE+2 and IMBE are patented technologies of DVSI;
no patent rights are granted here.

## Thanks

What is known of the pins and the bootloader's protocol comes from the public documents and sources of
[Ferrite](https://github.com/FerriteFW/ferrite) (PolyForm Noncommercial); the code here was written anew. The decoding of the
vocoders' parameters and their tables come from mbelib, the positions within P25's frames from DSD.
