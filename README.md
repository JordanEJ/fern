# Fern

Fern is firmware for the **EEGO A4** e-reader, with a calm home screen, no scrolling anywhere, and small
apps that you can write yourself. It is built on [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader).

![The home screen, the Apps menu, the control centre and the clock lock screen](docs/images/fern/screens.png)

> [!WARNING]
> This is a personal project, made and tested on one reader. It is only for the EEGO A4. Installing firmware
> can leave a reader unable to start, so make a full backup first. You use it at your own risk.
>
> Claude was used to create this project.

## What it adds to CrossPoint

- **Home screen** with the book you are reading, and Books, Apps and Settings.
- **Pages in place of scrolling**, in every list and menu.
- **Apps** from the SD card, written in Lua. Each one asks before it may use the internet or save data.
  Calendar (public iCloud calendars), Notes and Timer are in [`apps/`](apps).
- **Control centre** with light, Wi-Fi and Bluetooth, and the music playing on your iPhone.
- **Lock screens**: your photos, a hand-drawn clock, quotes, or the year in dots.
- **Settings** arranged on one page.

Reading itself (EPUB, fonts, dictionaries, languages and much more) is CrossPoint's work. The
[user guide](USER_GUIDE.md) and most files in [`docs/`](docs) are CrossPoint's too, so some menus have
different names in Fern.

## Make your own apps

An app is a folder with two small text files. There is nothing to compile.
**[Make your own apps](MAKING_APPS.md)** goes from a first app to one that reads from the internet, and lists
everything apps can do.

To install an app, copy its folder to `/apps` on the SD card and open **Apps**.

## Install it

Connect the reader to a computer with a USB cable, wake it, and open the
**[Fern installer](https://jordanej.github.io/fern-installer/)** in Chrome or Edge.

On a reader that already runs CrossPoint or Fern you can also download the `.bin` file from
[Releases](../../releases), copy it to the SD card and use **Update from SD card** in the settings.

The `sd-card.zip` file in the release has the apps and example quotes for the lock screen. Copy what is inside to
the top folder of the SD card, and put your own quotes in `quotes.txt`, one per line.

## Build it

You need [PlatformIO](https://platformio.org/install/cli) and Git.

```
git clone --recursive <address of this repository>
cd fern
pio run -e eego_a4
```

The firmware is then `.pio/build/eego_a4/firmware.bin`. Install it as above.

To try Fern on a computer (macOS shown):

```
brew install sdl2 openssl@3
pio run -e simulator_eego_a4 -t run_simulator
```

The name lives in one place, [`src/fern/Branding.h`](src/fern/Branding.h).

## Credits

**[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)** is what makes Fern possible.
Fern is a modified version of CrossPoint 2.1.0, and most of the code here was written by the CrossPoint
contributors. Their full history is kept in this repository. If you enjoy Fern, please consider supporting
CrossPoint.

Fern's look and feel was inspired by:

- **[Newt](https://github.com/VargasDevelopment/newt)** by Joseph Vargas, for the layout of the home screen.
- **eegoOS**, the original software of the EEGO A4, for the style of the settings.

It also uses:

- [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk), which drives the screen and the rest of the hardware
- [Lua](https://www.lua.org/), which runs the apps
- [Inkade](https://github.com/dpolenur/inkade), for the memory manager of the apps and the simulator setup
- [Fredoka](https://github.com/hafontia/Fredoka-One), the font of the name

Fern is independent. It is not made, checked or endorsed by CrossPoint, Newt or EEGO. Please report problems
with Fern here and not to them.

## Licence

The source code has the MIT licence, like CrossPoint: see [LICENSE](LICENSE). Third-party parts keep their
own licences, listed in [`licenses/`](licenses). Firmware that you build is under GPLv3 as a whole, because
it includes wolfSSL.
