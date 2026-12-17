# wfview Console

A rearranged control panel and dark theme for [wfview](https://wfview.org), the open-source remote control and waterfall program for Icom radios. The panel is grouped around a large tuning knob, the way a front panel is: band, mode and receive controls sit within reach, and the waterfall gets most of the window.

![wfview Console layout](/console/screenshot.png)

This is a fork of wfview 2.22. It changes how the controls are arranged and drawn. Connecting to the radio, audio, and radio commands are all still wfview's own code.

**Tested with:** an IC-7610 over the LAN, on MX Linux (Debian-based) with Qt 5. The mode, filter and preamp buttons are built from whatever the radio reports, so other Icom rigs should work, but they haven't been tried. Reports are welcome.

## What's different

**Above the knob:** the S-meter sits just left of the knob's center line, and the frequency readout just right of it, in a larger, modern font (IBM Plex Sans Condensed). In dual watch, the sub receiver's frequency appears next to the main one.

**Bands:** one button each for 160 to 6 m, plus GEN. They work like the radio's band keys, using its band stacking registers: coming from another band recalls the band's latest settings, and pressing the same band again steps through its three registers. 60 m has no register on the IC-7610, so that button goes to mid-band.

**Mode:** buttons for every mode the radio offers, filter (FIL1 to FIL3) and filter shape. A single DATA button steps through off, D1, D2 and D3. These replace the mode and filter dropdowns that used to sit under the scope.

**Receive:** NB, NR, IP+, DIGI-SEL, RX antenna, preamp buttons, and the attenuator and antenna selectors.

**Transmit:** Transmit, Tune, ATU, compression, VOX, CW, repeater/split setup and Memories.

**Receivers:** dual scope, dual watch, split, the main/sub buttons, and power on/off.

**Levels:** RF, AF, squelch, mic, power and monitor sliders.

**Menu bar:** the row of utility buttons along the bottom (Settings, Log, Rig Creator, connect and so on) moved into Radio, View, Tools, Settings and Help menus.

**Console theme:** charcoal panels, blue for anything switched on, and red reserved for Transmit.

The panel needs a window at least about 1,770 pixels wide.

## Building and installing

These steps install into `/usr/local`, alongside any wfview you already have from your distribution.

Install the build tools and libraries (Debian, Ubuntu, MX Linux and similar):

```
sudo apt install build-essential git qt5-qmake qtbase5-dev \
    libqt5serialport5-dev qtmultimedia5-dev libqt5multimedia5-plugins \
    libqt5websockets5-dev libqt5gamepad5-dev libqcustomplot-dev \
    libopus-dev libeigen3-dev portaudio19-dev librtaudio-dev libpulse-dev \
    libhidapi-dev libudev-dev fonts-ibm-plex
```

Get the source and build it. The compile takes several minutes.

```
git clone -b console-layout https://github.com/busyelectrons/wfview-console.git
cd wfview-console
mkdir build && cd build
qmake ../wfview.pro PREFIX=/usr/local
make -j$(nproc)
sudo make install
```

Start it with `/usr/local/bin/wfview`.

## Installing the theme

The layout works with any theme. To use the Console theme, close wfview, then from the `wfview-console` folder run:

```
bash console/install-console-theme.sh
```

It copies the theme into place (it asks for your password) and points wfview at it. It backs up your settings file first, and `--revert` switches back to the original theme.

If you start wfview with `--settings` and your own settings file, as with separate home and remote setups, run the script once for each file:

```
WFVIEW_CONF=~/.config/wfview/my-settings.conf bash console/install-console-theme.sh
```

## Tips

- **Saving settings:** use Settings → Save settings to keep changes such as the waterfall color palette.
- **One copy per radio:** two copies of wfview connected to the same radio fight over the audio stream, which shows up as dropouts and a climbing loss count in the status bar. Check with `pgrep -af wfview`.
- **Empty scope mode dropdown:** if the dropdown next to Detach is empty, an older rig file in `~/.local/share/wfview/wfview/rigs/` is probably overriding the one that came with wfview. Rename it (for example to `IC-7610.rig.old`) so the built-in definition is used.
- **Band edges:** set your ITU region in wfview's settings so the band markers on the scope match your allocations. The band buttons work whatever the region is set to.

## Known issues

- An occasional crash is being investigated.
- Audio dropouts have been seen on one Wi-Fi setup with no network packet loss. The cause hasn't been pinned down yet.
- The tuning knobs keep the default light gray look; the theme can't restyle them.

If you hit one of these, please open an issue here with what you were doing at the time.

## For developers

Nearly all of the change is in `src/consolelayout.cpp`, with small hooks in `wfmain`, `receiverwidget.h`, `freqctrl.h` and `wfview.pro`. Most of the panel is wfview's original widgets, moved into new groups, or new buttons that mirror original widgets kept running out of sight. wfview's own logic still enables, hides and updates everything, which keeps the change small and makes merging upstream updates straightforward.

## Credits and license

wfview is written by the wfview team: [wfview.org](https://wfview.org), source at [github.com/wf-group/wfview](https://github.com/wf-group/wfview). This fork is not affiliated with or supported by the wfview team, so please report problems with this layout here, not to them.

Modified by [YOUR NAME, CALLSIGN], 2026, from wfview 2.22 (commit 0985685): new control panel layout, band stacking register buttons, mode panel, menu bar, enlarged frequency display and the Console theme.

Like wfview, this is free software under the GNU General Public License, version 3. See [LICENSE](/LICENSE).
