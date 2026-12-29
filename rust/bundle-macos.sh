#!/bin/sh
# Crée "target/NDLR Rust.app". Avec --universal : Apple Silicon et Intel.
set -eu
cd "$(dirname "$0")"

version=$(sed -n 's/^version = "\(.*\)"/\1/p' Cargo.toml | head -n 1)
app="target/NDLR Rust.app"
export MACOSX_DEPLOYMENT_TARGET=11.0
# Le binaire ne garde pas les chemins de la machine qui le compile.
export RUSTFLAGS="--remap-path-prefix=$HOME=~ --remap-path-prefix=$PWD=ndlr"

if [ "${1:-}" = "--universal" ]; then
    rustup target add aarch64-apple-darwin x86_64-apple-darwin
    cargo build --release -p ndlr --target aarch64-apple-darwin --target x86_64-apple-darwin
    lipo -create -output target/ndlr-universal \
        target/aarch64-apple-darwin/release/ndlr target/x86_64-apple-darwin/release/ndlr
    binary=target/ndlr-universal
else
    cargo build --release -p ndlr
    binary=target/release/ndlr
fi

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$binary" "$app/Contents/MacOS/ndlr"
cp ../Resources/NDLR.icns "$app/Contents/Resources/AppIcon.icns"
python3 licences.py > "$app/Contents/Resources/Licences.txt"
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>NDLR Rust</string>
    <key>CFBundleDisplayName</key><string>NDLR Rust</string>
    <key>CFBundleIdentifier</key><string>com.patrickpirat.ndlr.rust</string>
    <key>CFBundleExecutable</key><string>ndlr</string>
    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSMinimumSystemVersion</key><string>11.0</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>LSAppNapIsDisabled</key><true/>
</dict>
</plist>
PLIST
codesign --force --sign - "$app"
echo "Application créée : $PWD/$app"
