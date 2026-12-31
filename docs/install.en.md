# Installing Myna

For the BT-9000 and the Radtel RT-950 Pro. This is experimental firmware, at your own risk. Transmitting needs a licence;
follow the rules of your country.

## Know this first

- The stock bootloader and the radio's calibration are never written. If flashing breaks off, switch the radio off and on and
  flash again.
- On its first start Myna writes its own channels and settings to the radio's memory, and stock's channels and settings there are
  lost. If you may want to go back to stock, first back up the whole SPI flash with another tool. Myna's own backup comes too late
  for that.
- It transmits with about 50 mW. Connect an antenna or a dummy load first.

## What you need

- A programming cable, with its driver installed
- Chrome or Edge (Firefox and Safari cannot use the serial port)
- A well charged battery

## Flash the firmware

1. Unpack the whole archive into a folder. Do not open it from inside the archive.
2. Connect the cable, switch the radio on, and close other programs that use the cable.
3. Open `index.html` in the folder `cps` with Chrome or Edge. The language is chosen at the top right.
4. Choose Firmware on the left, press Open… and choose the `.btf` file in the folder `firmware`.
5. Press Flash, confirm, and choose the cable's port.
6. When it says "Switch the radio off and on now", do so. The first time, from stock firmware, takes about a minute; later updates
   take about 10 seconds and need no switching off.
7. "Done" means it worked. If it did not, start again from step 4.

## Fonts and languages

The radio speaks English at first. To see names in other alphabets, or to use another language: press Connect, choose Languages and
fonts on the left, tick what you want and press Write languages and fonts. The radio's language is chosen in its menu, under Display.

## Your station

1. Choose My station on the left and type your callsign and DMR ID.
2. Add your contacts, channels and zones.
3. Press Write to radio.

## More

- ID list: shows callsign, name and country of a caller. Choose ID list on the left and follow the page: it takes the lists from
  radioid.net.
- Satellites: choose Satellites on the left and follow the page to get the orbits. Renew them every week or two.

Keys and features: https://github.com/va3bpf/MynaRadio
