#!/bin/bash
# Regenerates Lunar's icons over Brave's from the SVGs in this folder
# (macOS only: needs qlmanage, sips, iconutil and Xcode's swiftc and actool).
# Usage: lunar/branding/generate_icons.sh   (from anywhere)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BRAVE="$(cd "$HERE/../.." && pwd)"
THEME="$BRAVE/app/theme"
RES="$BRAVE/components/resources"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

xcrun swiftc -O "$HERE/render.swift" -o "$TMP/render" 2>/dev/null
svg() { "$TMP/render" svg "$1" "$2" "$3" "$4"; }  # svg <in> <out> <w> <h>
size_of() { sips -g "pixel$2" "$1" | awk "/pixel$2/{print \$2}"; }

# App icon: qlmanage handles its blur filters; it paints a white background,
# which is fine because the icon is a full-bleed square. macOS 26+ rounds
# app icons itself and puts icons with transparent edges on a white plate.
sed -e 's/width="1024" height="1024" viewBox="0 0 1024 1024"/width="824" height="824" viewBox="100 100 824 824"/' \
    -e 's/rx="185"/rx="0"/' "$HERE/lunar_icon.svg" > "$TMP/mac.svg"
qlmanage -t -s 1024 -o "$TMP" "$TMP/mac.svg" >/dev/null 2>&1
mv "$TMP/mac.svg.png" "$TMP/mac_1024.png"
# In-app logos: the same tile with rounded, transparent corners (185/824).
"$TMP/render" round "$TMP/mac_1024.png" "$TMP/full_1024.png" 0.2245
sed -e 's/rx="0"/rx="185"/' "$TMP/mac.svg" > "$THEME/brave/product_logo.svg"

# product_logo_<N>*.png, resized to each file's existing size.
find "$THEME/brave" "$THEME/default_100_percent/brave" \
     "$THEME/default_200_percent/brave" -path '*/android' -prune -o \
     -name 'product_logo_[0-9]*.png' ! -name '*mono*' -print |
while read -r f; do
  w=$(size_of "$f" Width)
  sips -z "$w" "$w" "$TMP/full_1024.png" --out "$f" >/dev/null
done

# macOS: app.icns and Assets.car (AppIcon) for every channel.
ICONSET="$TMP/AppIcon.iconset"
XCASSETS="$TMP/Assets.xcassets"
APPICON="$XCASSETS/AppIcon.appiconset"
mkdir -p "$ICONSET" "$APPICON"
images=""
for s in 16 32 128 256 512; do
  for scale in 1 2; do
    px=$((s * scale))
    if [ "$scale" = 1 ]; then n="icon_${s}x${s}.png"; else n="icon_${s}x${s}@2x.png"; fi
    sips -z "$px" "$px" "$TMP/mac_1024.png" --out "$ICONSET/$n" >/dev/null
    cp "$ICONSET/$n" "$APPICON/$n"
    images="$images{\"idiom\":\"mac\",\"size\":\"${s}x${s}\",\"scale\":\"${scale}x\",\"filename\":\"$n\"},"
  done
done
echo "{\"info\":{\"version\":1,\"author\":\"xcode\"}}" > "$XCASSETS/Contents.json"
echo "{\"images\":[${images%,}],\"info\":{\"version\":1,\"author\":\"xcode\"}}" > "$APPICON/Contents.json"
iconutil -c icns "$ICONSET" -o "$TMP/app.icns"
xcrun actool --compile "$TMP" --platform macosx --minimum-deployment-target 10.15 \
  --app-icon AppIcon --output-partial-info-plist "$TMP/partial.plist" \
  "$XCASSETS" >/dev/null
for d in "" beta dev development nightly; do
  cp "$TMP/app.icns" "$THEME/brave/mac/$d/app.icns"
  cp "$TMP/Assets.car" "$THEME/brave/mac/$d/Assets.car"
done

# Mark variants: mark <face> <shadow> <crater> <out.svg>
mark() {
  sed -e "s/FACE/$1/g" -e "s/SHADOW/$2/g" -e "s/CRATER/$3/g" \
    "$HERE/lunar_mark.svg" > "$4"
}

# Shields toolbar button (replaces the lion), on and off.
SHIELDS="$BRAVE/components/brave_shields/resources"
mark '#D6CFE8' '#A99FC6' '#E7E2F3' "$TMP/mark_on.svg"
mark '#C9CCD3' '#8F949E' '#DCDEE3' "$TMP/mark_off.svg"
svg "$TMP/mark_on.svg" "$SHIELDS/icon.png" 64 64
svg "$TMP/mark_off.svg" "$SHIELDS/icon-off.png" 54 54

# New tab page favicon (replaces the grey lion), for light and dark themes.
mark '#80868b' '#5f6368' '#9aa0a6' "$TMP/ntp_light.svg"
mark '#e3e3e3' '#b4b4b4' '#f2f2f2' "$TMP/ntp_dark.svg"
for scale in 100 200; do
  for theme in light dark; do
    f="$RES/default_${scale}_percent/favicon_ntp_$theme.png"
    w=$(size_of "$f" Width)
    svg "$TMP/ntp_$theme.svg" "$f" "$w" "$w"
  done
done

# Wordmarks (replace "brave"): dark text, and white text for dark backgrounds.
sed -e 's/fill="TEXT"/fill="#1d1d1f"/' "$HERE/lunar_wordmark.svg" > "$TMP/wm_dark.svg"
sed -e 's/fill="TEXT"/fill="#ffffff"/' "$HERE/lunar_wordmark.svg" > "$TMP/wm_white.svg"
for scale in 100 200; do
  dir="$THEME/default_${scale}_percent/brave"
  for f in product_logo_name_22 product_logo_name_48 product_logo_name_22_white product_logo_white; do
    case $f in *white*) src="$TMP/wm_white.svg" ;; *) src="$TMP/wm_dark.svg" ;; esac
    svg "$src" "$dir/$f.png" "$(size_of "$dir/$f.png" Width)" "$(size_of "$dir/$f.png" Height)"
  done
done

echo "Lunar icons generated."
