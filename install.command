#!/bin/bash
# Builds ChurchMix on this Mac and puts it in your Applications folder (the one in your home folder).
set -e
cd "$(dirname "$0")"
if ! xcode-select -p >/dev/null 2>&1; then
  xcode-select --install || true
  echo; echo "Apple's free Command Line Tools are needed first."
  echo "Click Install in the window that opened, wait for it to finish, then run this installer again."; exit 1
fi
APP="$HOME/Applications/ChurchMix.app"
if pgrep -x churchmix >/dev/null; then echo "ChurchMix is open. Quit it first, then run this again."; exit 1; fi
# Which icon? The picture ICONS.png shows them. The choice is remembered for the next update.
PICK="$HOME/.churchmix/icon-color"; WAS="$(cat "$PICK" 2>/dev/null || true)"; [ -f "src/icons/$WAS.icns" ] || WAS=2
N=""; echo; echo "Which icon do you want? 1 = orange, 2 = black with orange. Type the number and press Return."
echo "Not sure? Just press Return for number $WAS. ICONS.png in this folder shows both."
{ read -r N < /dev/tty; } 2>/dev/null || true
N="$(printf %s "$N" | tr -cd 0-9)"; [ -f "src/icons/$N.icns" ] || N="$WAS"
mkdir -p "$HOME/.churchmix"; echo "$N" > "$PICK"; echo "Using icon $N."; echo
echo "Building ChurchMix. This takes a minute or two..."
B="$(mktemp -d)"
clang -O2 -w -c src/miniaudio.c -o "$B/miniaudio.o"
clang++ -std=c++17 -O3 -ffast-math -fno-finite-math-only -w src/main.cpp "$B/miniaudio.o" -o "$B/churchmix" -framework CoreFoundation -framework CoreAudio -framework CoreMIDI -framework AudioToolbox -lpthread -lm
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "src/icons/$N.icns" "$APP/Contents/Resources/ChurchMix.icns" || true
cp "$B/churchmix" "$APP/Contents/MacOS/churchmix"
EXE=ChurchMix-window
if ! clang -fobjc-arc -O2 -w src/window.m -o "$APP/Contents/MacOS/$EXE" -framework Cocoa -framework WebKit -framework AVFoundation 2>"$B/window.log"; then
  EXE=churchmix  # still works, in the web browser instead of its own window
  echo "Note: the ChurchMix window could not be built, so it will open in your web browser. Send this to get it fixed:"; head -20 "$B/window.log"
fi
cat > "$APP/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$EXE</string>
<key>CFBundleIdentifier</key><string>local.churchmix.app</string>
<key>CFBundleName</key><string>ChurchMix</string>
<key>CFBundleIconFile</key><string>ChurchMix</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.24</string>
<key>CFBundleVersion</key><string>1</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/><key>NSAllowsArbitraryLoadsInWebContent</key><true/></dict>
<key>LSAppNapIsDisabled</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>ChurchMix reads channel names and gain settings from your X32. It never changes the mixer.</string>
<key>NSMicrophoneUsageDescription</key><string>ChurchMix needs to hear the channels coming from your mixer.</string>
</dict></plist>
P
codesign --force -s - "$APP"
touch "$APP"  # so the Mac notices the icon
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$APP" 2>/dev/null || true
rm -r "$B"
echo; echo "Done. ChurchMix is in the Applications folder inside your home folder."
open "$APP"
