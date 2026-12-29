# clicky

![Clicky: keycaps spelling "clicky" with one key pressed, the waveform of its click, and the settings window with sound, volume, reverb and echo controls](docs/hero.png)

Plays mechanical keyboard sounds on every keypress, on Linux with PipeWire. Works on Wayland and X11.

- 26 sounds:
  - Clicky: Cherry Blue, Box Navy, Blue Alps, buckling spring
  - Tactile: Cherry Brown, Holy Panda, Topre
  - Linear: Cherry Red and Black, NK Cream, Gateron Ink, Alpaca, Turquoise, Everglide
  - Damped, typewriter, bubble, wood block, retro game, kalimba
- Separate press and release clicks, with little added delay (128-sample audio buffer)
- Adjustable small-room reverb and soft echo
- Tray icon with a settings window and a box to try your typing in, plus a command line tool

## Install

You need PipeWire (with its development files), `pactl`, systemd, `make`, `pkg-config` and GCC 14 or newer. The tray app needs PyQt6.

```
make install
```

Run it as your normal user. It asks for sudo once, to install the keyboard helper. `make uninstall` removes everything.

## Use

```
clicky gui               # settings window and tray icon
clicky toggle            # start or stop the clicks
clicky on | off          # same, and remember it for the next login
clicky sound [NAME|next] # list or change sounds
clicky vol [0-100|+N|-N]
clicky reverb [0-100|+N|-N]
clicky echo [0-100|+N|-N]
clicky defaults          # volume 35, reverb 10, echo 1
```

Right-click the tray icon to choose whether the clicks start when you log in.

## Effects

- **Reverb** adds the sound of a small room.
- **Echo** adds soft repeats that alternate left and right and fade out.

Set either to 0 to turn it off. Defaults: volume 35%, reverb 10%, echo 1%. `clicky defaults` brings them back and keeps your chosen sound.

## Privacy

Reading the keyboard needs special permission. Only a small helper, `clickysound-keys` ([keys.c](keys.c)), gets it (setgid `input`), so you don't have to add yourself to the `input` group. It reports only "normal or big key, down or up", never which key. Nothing is stored or sent anywhere.

Any program you run can start the helper too, and would see that same key timing.

## More sounds

`add-pack.py` converts [Mechvibes](https://mechvibes.com) v2 sound packs (needs ffmpeg and numpy):

```
./add-pack.py path/to/pack sounds/NAME && make install-user
```

`extra-packs.py` builds the sounds that don't come from Mechvibes.

## License

The code is under the [MIT License](LICENSE).

The sounds in `sounds/` have their own terms, listed in [sounds/CREDITS](sounds/CREDITS):

- Cherry, Topre, Everglide and damped sounds: from [Mechvibes](https://mechvibes.com), Copyright (c) Hai Nguyen, [CC BY 4.0](sounds/LICENSE), modified. If you share them, keep the credit.
- Other switches: from [kbsim](https://github.com/tplai/kbsim), Copyright (c) Thomas Lai, MIT, modified.
- Typewriter: from [daktilo](https://github.com/orhun/daktilo), Copyright (c) Orhun Parmaksız, MIT, modified.
- Bubble, wood, retro, kalimba: synthesized for this project, MIT.
