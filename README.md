# clicky

Plays mechanical keyboard sounds on every keypress, on Linux with PipeWire. Works on Wayland and X11.

- 12 sounds made from real recordings: Cherry MX Blue, Brown, Red and Black, Topre, Everglide, and two damped ones
- Separate press and release clicks, with little added delay (128-sample audio buffer)
- Adjustable small-room reverb
- Tray icon with a settings window, plus a command line tool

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
```

## Privacy

Reading the keyboard needs special permission. Only a small helper, `clickysound-keys` ([keys.c](keys.c)), gets it (setgid `input`), so you don't have to add yourself to the `input` group. It reports only "normal or big key, down or up", never which key. Nothing is stored or sent anywhere.

Any program you run can start the helper too, and would see that same key timing.

## More sounds

`add-pack.py` converts [Mechvibes](https://mechvibes.com) v2 sound packs (needs ffmpeg and numpy):

```
./add-pack.py path/to/pack sounds/NAME && make install-user
```

## License

The code is under the [MIT License](LICENSE).

The sounds in `sounds/` are not: they come from [Mechvibes](https://mechvibes.com), Copyright (c) Hai Nguyen, and are used under [CC BY 4.0](sounds/LICENSE), with changes. If you share them, keep the credit. Details in [sounds/CREDITS](sounds/CREDITS).
