CC=c++
CFLAGS=-std=c++2a -Wall -O2 -shared -fPIC
# CFLAGS=-std=c++2a -Wall -O0 -g -shared -fPIC
# Preserve symbols for debug builds and allow packagers to override stripping.
LINUX_LDFLAGS ?= $(if $(filter -g%,$(CFLAGS)),,-s)

SRC=./Photino.Native
SRC_SHARED=$(SRC)/Shared
SRC_WIN=$(SRC)/Windows
SRC_MAC=$(SRC)/macOS
SRC_LIN=$(SRC)/Linux

DEST_PATH=./lib
DEST_PATH_X64=$(DEST_PATH)/x64
DEST_PATH_ARM64=$(DEST_PATH)/arm64

DEST_FILE=Photino.Native

all:
	# "make all is unavailable, use [windows|mac|linux](-x64|arm64)."

windows: clean-x64 build-photino-windows

mac-universal: build-photino-mac-universal

# Keep the universal build for direct consumers. NuGet selects a single runtime.
.PHONY: mac-nuget
mac-nuget: mac-universal
	mkdir -p $(DEST_PATH)/nuget/x64 $(DEST_PATH)/nuget/arm64
	lipo $(DEST_PATH_X64)/$(DEST_FILE).dylib -thin x86_64 -output $(DEST_PATH)/nuget/x64/$(DEST_FILE).dylib
	lipo $(DEST_PATH_X64)/$(DEST_FILE).dylib -thin arm64 -output $(DEST_PATH)/nuget/arm64/$(DEST_FILE).dylib
	bash Photino.Test/MacPackage.sh $(DEST_PATH)

.PHONY: test-mac-fullscreen
test-mac-fullscreen: mac-universal
	@set -e; scratch=$$(mktemp -d); trap 'rm -f "$$scratch/test"; rmdir "$$scratch"' EXIT; \
		$(CC) -std=c++20 -framework Cocoa Photino.Test/FullScreen.mac.mm $(DEST_PATH_X64)/$(DEST_FILE).dylib -o "$$scratch/test"; \
		"$$scratch/test"

linux-x64: install-linux-dependencies
	$(MAKE) build-photino-linux-x64
linux-arm64: install-linux-dependencies
	$(MAKE) build-photino-linux-arm64

build-photino-windows:
	# "build-photino-windows is not defined"

build-photino-mac-universal:
	mkdir -p $(DEST_PATH_X64)
	$(CC) -o $(DEST_PATH_X64)/$(DEST_FILE).dylib\
		  $(CFLAGS)\
		  -mmacosx-version-min=14.0\
		  -arch x86_64\
		  -arch arm64\
		  -framework Cocoa\
		  -framework WebKit\
		  -framework UserNotifications\
		  -framework Security\
		  $(SRC)/Photino.Mac.AppDelegate.mm\
		  $(SRC)/Photino.Mac.UiDelegate.mm\
		  $(SRC)/Photino.Mac.WindowDelegate.mm\
		  $(SRC)/Photino.Mac.NavigationDelegate.mm\
		  $(SRC)/Photino.Mac.UrlSchemeHandler.mm\
		  $(SRC)/Photino.Mac.NSWindowBorderless.mm\
		  $(SRC)/Photino.Mac.Dialog.mm\
		  $(SRC)/Photino.Mac.mm\
		  -x objective-c++ $(SRC)/Exports.cpp

install-linux-dependencies:
	sudo apt-get update\
	&& sudo apt-get install -y libgtk-3-dev libwebkit2gtk-4.1-dev libnotify4 libnotify-dev

# Run in a desktop session with the same WebKit dependencies as the Linux build.
.PHONY: test-linux-chrome
test-linux-chrome:
	@set -e; scratch=$$(mktemp -d); trap 'rm -f "$$scratch/test"; rmdir "$$scratch"' EXIT; \
		$(CC) -std=c++20 Photino.Test/LinuxChromeTest.cpp -o "$$scratch/test" `pkg-config --cflags --libs gtk+-3.0` -ldl; \
		"$$scratch/test"

.PHONY: test-linux-startup
test-linux-startup:
	@set -e; scratch=$$(mktemp -d); trap 'rm -rf -- "$$scratch"' EXIT; \
		export XDG_DATA_HOME="$$scratch/data" XDG_CACHE_HOME="$$scratch/cache"; \
		$(CC) -std=c++20 Photino.Test/LinuxStartupTest.cpp $(SRC)/Photino.Linux.cpp $(SRC)/Photino.Linux.Dialog.cpp $(SRC)/Exports.cpp \
			-o "$$scratch/test" `pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1 libnotify x11`; \
		timeout 60 "$$scratch/test"

.PHONY: test-linux-context
test-linux-context:
	@set -e; scratch=$$(mktemp -d); trap 'rm -rf -- "$$scratch"' EXIT; \
		binary="$$scratch/test"; export XDG_DATA_HOME="$$scratch/data" XDG_CACHE_HOME="$$scratch/cache"; \
		$(CC) -std=c++20 Photino.Test/LinuxContextTest.cpp -o "$$binary" `pkg-config --cflags --libs webkit2gtk-4.1`; \
		"$$binary"

build-photino-linux-x64:
	mkdir -p $(DEST_PATH_X64)
	$(CC) -o $(DEST_PATH_X64)/$(DEST_FILE).so\
		  $(CFLAGS) $(LINUX_LDFLAGS)\
		  $(SRC)/Photino.Linux.Dialog.cpp\
		  $(SRC)/Photino.Linux.cpp\
		  $(SRC)/Exports.cpp\
		  `pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1 libnotify x11`

build-photino-linux-arm64:
	mkdir -p $(DEST_PATH_ARM64)
	$(CC) -o $(DEST_PATH_ARM64)/$(DEST_FILE).so\
		  $(CFLAGS) $(LINUX_LDFLAGS)\
		  $(SRC)/Photino.Linux.Dialog.cpp\
		  $(SRC)/Photino.Linux.cpp\
		  $(SRC)/Exports.cpp\
		  `pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1 libnotify x11`

clean-x64:
	rm -rf $(DEST_PATH_X64)/* && mkdir -p $(DEST_PATH_X64)

clean-arm64:
	rm -rf $(DEST_PATH_ARM64)/* && mkdir -p $(DEST_PATH_ARM64)
