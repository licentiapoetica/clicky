CFLAGS = -O2 -Wall -std=gnu23

all: clickysound clickysound-keys

clickysound: player.c
	$(CC) $(CFLAGS) $$(pkg-config --cflags libpipewire-0.3) $< -o $@ $$(pkg-config --libs libpipewire-0.3) -lm

clickysound-keys: keys.c
	$(CC) $(CFLAGS) $< -o $@

# Run as your normal user; sudo is only used for the keyboard helper.
install: all
	sudo install -o root -g input -m 2755 clickysound-keys /usr/local/bin/clickysound-keys
	$(MAKE) install-user

# Everything except the keyboard helper: no sudo needed.
install-user: clickysound
	mkdir -p $(HOME)/.local/share/clickysound
	cp -r sounds/. $(HOME)/.local/share/clickysound/
	install -Dm755 -t $(HOME)/.local/bin clickysound clicky clicky-tray
	mkdir -p $(HOME)/.local/share/applications $(HOME)/.config/autostart
	sed "s|@BIN@|$(HOME)/.local/bin|" clicky-tray.desktop > $(HOME)/.local/share/applications/clicky-tray.desktop
	sed "s|@BIN@/clicky-tray|& --hidden|; s|@BIN@|$(HOME)/.local/bin|" clicky-tray.desktop > $(HOME)/.config/autostart/clicky-tray.desktop
	install -Dm644 -t $(HOME)/.config/systemd/user clickysound.service
	systemctl --user daemon-reload
	systemctl --user enable clickysound.service
	systemctl --user restart clickysound.service
	# first install: set the default volume, reverb and echo
	[ -e "$${XDG_CONFIG_HOME:-$(HOME)/.config}/clickysound/config" ] || $(HOME)/.local/bin/clicky defaults

uninstall:
	-systemctl --user disable --now clickysound.service
	rm -f $(HOME)/.local/bin/clickysound $(HOME)/.local/bin/clicky $(HOME)/.local/bin/clicky-tray $(HOME)/.local/share/applications/clicky-tray.desktop $(HOME)/.config/autostart/clicky-tray.desktop $(HOME)/.config/systemd/user/clickysound.service
	rm -rf $(HOME)/.local/share/clickysound $(HOME)/.config/clickysound
	sudo rm -f /usr/local/bin/clickysound-keys

clean:
	rm -f clickysound clickysound-keys

.PHONY: all install install-user uninstall clean
