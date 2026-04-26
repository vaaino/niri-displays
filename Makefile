CC      = gcc
CFLAGS  = -O2 -Wall -Wextra $(shell pkg-config --cflags raylib 2>/dev/null)
LIBS    = $(shell pkg-config --libs raylib 2>/dev/null || echo "-lraylib") -lm
TARGET  = niri-displays
SRC     = niri-displays.c

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LIBS)

install: $(TARGET)
	sudo install -Dm755 $(TARGET) /usr/local/bin/$(TARGET)
	sudo install -Dm644 $(TARGET).desktop /usr/share/applications/$(TARGET).desktop

clean:
	rm -f $(TARGET)

.PHONY: install clean uninstall

uninstall:
	sudo rm -f /usr/local/bin/$(TARGET)
	sudo rm -f /usr/share/applications/$(TARGET).desktop
