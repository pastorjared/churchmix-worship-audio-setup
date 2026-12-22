#!/bin/bash
# Packs what goes on the church Mac into dev/out/ChurchMix VERSION.zip, always in a folder called churchmix.
set -e
cd "$(dirname "$0")/.."; R="$PWD"; V="$(sed -n 's/.*CFBundleShortVersionString<\/key><string>\([^<]*\).*/\1/p' install.command)"
for f in engine.h logic.h main.cpp ui.html; do cmp -s src/$f tools/base/$f || { echo "tools/base/$f is not the same as src/$f. Copy it for a release."; exit 1; }; done
T="$(mktemp -d)"; mkdir -p "$T/churchmix" dev/out
git ls-files -z -- . ':!dev' ':!README.md' ':!.gitignore' ':!.gitattributes' | while IFS= read -r -d '' f; do mkdir -p "$T/churchmix/$(dirname "$f")"; cp -p "$f" "$T/churchmix/$f"; done
rm -f "dev/out/ChurchMix $V.zip"; (cd "$T" && zip -9qr "$R/dev/out/ChurchMix $V.zip" churchmix); rm -r "$T"; echo "dev/out/ChurchMix $V.zip"
