#!/usr/bin/env bash
#
# Creates RMG-K.app (and optionally a .dmg) from a portable install.
# Based on the one of https://github.com/estefan3112/RMG-macOS (GPLv3).
#
# usage: Package/macOS/Create.sh [bin dir] [output dir]
#   bin dir    - portable install, default: Bin/Release
#   output dir - where RMG-K.app is created, default: Build/macOS
#
# environment variables:
#   CODESIGN_IDENTITY - signing identity, default: "-" (ad-hoc signature)
#                       a real identity also enables the hardened runtime
#   CREATE_DMG        - set to 1 to also create a .dmg next to RMG-K.app
#   BUNDLE_ID         - bundle identifier, default: io.github.jay-day.RMG-K
#   MACDEPLOYQT       - path to macdeployqt, default: Homebrew's
#   MOLTENVK_LIB      - path to libMoltenVK.dylib, default: Homebrew's
#   RMG_VERSION       - version string, default: git describe or VERSION file
#
# This has to keep working with the bash 3.2 that comes with macOS.
#
set -euo pipefail

script_dir="$(cd "$(dirname "$0")" && pwd)"
toplvl_dir="$(cd "$script_dir/../.." && pwd)"
bin_dir="$(cd "${1:-$toplvl_dir/Bin/Release}" && pwd)"
out_dir="${2:-$toplvl_dir/Build/macOS}"
identity="${CODESIGN_IDENTITY:--}"
bundle_id="${BUNDLE_ID:-io.github.jay-day.RMG-K}"
brew_prefix="$(brew --prefix)"
macdeployqt="${MACDEPLOYQT:-$brew_prefix/bin/macdeployqt}"
moltenvk="${MOLTENVK_LIB:-$brew_prefix/lib/libMoltenVK.dylib}"

version="${RMG_VERSION:-$(git -C "$toplvl_dir" describe --tags --always --match "v*" 2> /dev/null || cat "$toplvl_dir/VERSION")}"
# CFBundleShortVersionString only allows numbers and dots
plist_version="$(printf '%s' "$version" | sed -nE 's/^v?([0-9]+(\.[0-9]+){0,2}).*/\1/p')"
case "$version" in
    *.*) ;;
    *) # an abbreviated commit hash, without a tag
        plist_version="$(sed -E 's/^v//' "$toplvl_dir/VERSION")" ;;
esac
[ -n "$plist_version" ] || plist_version="0"
# Homebrew's libraries only support the macOS version they
# were built for and newer
min_macos="${MACOSX_DEPLOYMENT_TARGET:-$(sw_vers -productVersion | cut -d. -f1).0}"

app="$out_dir/RMG-K.app"
contents="$app/Contents"
frameworks="$contents/Frameworks"

is_mach_o()
{
    case "$(file -b "$1")" in
        *Mach-O*) return 0 ;;
    esac
    return 1
}

# prints what $1 links against, without its own install name
linked_libraries()
{
    otool -L "$1" | tail -n +2 | awk -v id="$(otool -D "$1" | tail -n +2)" '$1 != id { print $1 }'
}

fail()
{
    echo "error: $1" >&2
    exit 1
}

[ -x "$macdeployqt" ] || fail "macdeployqt not found at $macdeployqt (brew install qtbase)"
[ -f "$moltenvk" ]    || fail "MoltenVK not found at $moltenvk (brew install molten-vk)"
[ -f "$bin_dir/RMG-K" ] || fail "RMG-K not found in $bin_dir, build it first"

echo "==> Creating $app (version $version)"
rm -rf "$app"
mkdir -p "$contents/MacOS" "$contents/Resources" "$frameworks"

# 1. copy the portable install, RMG-Core finds the
#    shared data in Contents/Resources/Data when it
#    runs from an app bundle. Settings and saves of
#    a portable install stay behind
for path in RMG-K libRMG-Core.dylib Core Plugin
do
    cp -R "$bin_dir/$path" "$contents/MacOS/"
done
cp -R "$bin_dir/Data" "$contents/Resources/Data"

# 2. deploy Qt and all other Homebrew libraries into the bundle,
#    this has to happen before step 3, macdeployqt doesn't accept
#    @executable_path references in anything but the executable.
#
#    macdeployqt would deploy *every* Qt plugin it can find,
#    so only the ones that RMG-K needs are copied,
#    and macdeployqt runs with -no-plugins
qt_plugin_dir="$("$brew_prefix/bin/qtpaths" --query QT_INSTALL_PLUGINS)"
copy_qt_plugin()
{
    [ -f "$qt_plugin_dir/$1" ] || return 1
    mkdir -p "$contents/PlugIns/$(dirname "$1")"
    cp -L "$qt_plugin_dir/$1" "$contents/PlugIns/$1"
    chmod u+w "$contents/PlugIns/$1"
}
for plugin in platforms/libqcocoa.dylib styles/libqmacstyle.dylib \
    imageformats/libqsvg.dylib iconengines/libqsvgicon.dylib
do
    copy_qt_plugin "$plugin" || fail "Qt plugin $plugin not found in $qt_plugin_dir"
done
# the lobby and the update check need TLS
has_tls=0
for plugin in tls/libqopensslbackend.dylib tls/libqsecuretransportbackend.dylib
do
    copy_qt_plugin "$plugin" && has_tls=1
done
[ "$has_tls" = 1 ] || fail "no Qt TLS plugin found in $qt_plugin_dir"
printf '[Paths]\nPlugins = PlugIns\n' > "$contents/Resources/qt.conf"

# Qt's own Japanese texts, next to RMG-K's
qt_translation="$("$brew_prefix/bin/qtpaths" --query QT_INSTALL_TRANSLATIONS)/qtbase_ja.qm"
[ -f "$qt_translation" ] || fail "$qt_translation not found (brew install qttranslations)"
mkdir -p "$contents/Resources/Data/Translations"
cp -L "$qt_translation" "$contents/Resources/Data/Translations/"

deploy_args=()
while IFS= read -r -d '' f
do
    [ "$f" = "$contents/MacOS/RMG-K" ] && continue
    is_mach_o "$f" || continue
    deploy_args+=("-executable=$f")
done < <(find "$contents/MacOS" "$contents/PlugIns" -type f -print0)
echo "==> Running macdeployqt"
"$macdeployqt" "$app" -no-plugins "${deploy_args[@]}" "-libpath=$brew_prefix/lib" -verbose=1

# 3. ensure there's exactly one libRMG-Core, in Frameworks, and point
#    RMG-K and every plugin at it, the plugins have to share the
#    RMG-Core instance that RMG-K itself uses
core_ref="@executable_path/../Frameworks/libRMG-Core.dylib"
if [ -f "$frameworks/libRMG-Core.dylib" ]
then # macdeployqt already copied it
    rm -f "$contents/MacOS/libRMG-Core.dylib"
else
    mv "$contents/MacOS/libRMG-Core.dylib" "$frameworks/"
fi
install_name_tool -id "$core_ref" "$frameworks/libRMG-Core.dylib"
while IFS= read -r -d '' f
do
    is_mach_o "$f" || continue
    while IFS= read -r ref
    do
        case "$ref" in
            "$core_ref") ;;
            */libRMG-Core.dylib|libRMG-Core.dylib) install_name_tool -change "$ref" "$core_ref" "$f" ;;
        esac
    done < <(linked_libraries "$f")
done < <(find "$contents/MacOS" "$frameworks" -type f -not -path "*.framework/*" -print0)

# 4. macdeployqt leaves @rpath references of some Homebrew libraries
#    alone (i.e libbrotlidec -> @rpath/libbrotlicommon with an rpath of
#    @loader_path/../lib), point those directly at the copy in Frameworks
while IFS= read -r -d '' f
do
    is_mach_o "$f" || continue
    while IFS= read -r ref
    do
        case "$ref" in
            @rpath/*.framework/*) ;;
            @rpath/*)
                lib="${ref#@rpath/}"
                if [ -f "$frameworks/$lib" ]
                then
                    install_name_tool -change "$ref" "@loader_path/$lib" "$f"
                fi
                ;;
        esac
    done < <(linked_libraries "$f")
done < <(find "$frameworks" -maxdepth 1 -type f -name "*.dylib" -print0)
# and give RMG-K an rpath to Frameworks as well, for anything
# that still uses @rpath (i.e the Qt frameworks)
case "$(otool -l "$contents/MacOS/RMG-K")" in
    *"path @executable_path/../Frameworks "*) ;;
    *) install_name_tool -add_rpath "@executable_path/../Frameworks" "$contents/MacOS/RMG-K" ;;
esac

# 5. MoltenVK (Vulkan on Metal) for paraLLEl-RDP, RMG-K loads it from
#    Contents/Frameworks at runtime (see Utilities/MacVulkan.cpp),
#    so nothing links against it and macdeployqt doesn't deploy it
cp -L "$moltenvk" "$frameworks/libMoltenVK.dylib"
chmod u+w "$frameworks/libMoltenVK.dylib"
install_name_tool -id "@executable_path/../Frameworks/libMoltenVK.dylib" "$frameworks/libMoltenVK.dylib"

# 6. fail when anything still links against Homebrew, or references
#    a library that doesn't exist in the bundle, such a bundle only
#    works on the build machine (or not at all)
leftovers=""
while IFS= read -r -d '' f
do
    is_mach_o "$f" || continue
    while IFS= read -r ref
    do
        case "$ref" in
            @loader_path/*)     target="$(dirname "$f")/${ref#@loader_path/}" ;;
            @executable_path/*) target="$contents/MacOS/${ref#@executable_path/}" ;;
            @rpath/*)           target="$frameworks/${ref#@rpath/}" ;;
            /usr/lib/*|/System/*) continue ;;
            *)                  target="" ;;
        esac
        if [ -z "$target" ] || [ ! -e "$target" ]
        then
            leftovers="$leftovers$f: $ref"$'\n'
        fi
    done < <(linked_libraries "$f")
done < <(find "$app" -type f -print0)
if [ -n "$leftovers" ]
then
    fail "these binaries link against libraries that aren't in the bundle:"$'\n'"$leftovers"
fi

# 7. Info.plist and icon
sed -e "s/@VERSION@/$plist_version/g" \
    -e "s/@MIN_MACOS@/$min_macos/g" \
    -e "s/@BUNDLE_ID@/$bundle_id/g" \
    "$script_dir/Info.plist.in" > "$contents/Info.plist"
plutil -lint "$contents/Info.plist"
if command -v rsvg-convert > /dev/null
then
    icon_dir="$(mktemp -d)"
    iconset="$icon_dir/RMG-K.iconset"
    icon_svg="$toplvl_dir/Package/io.github.jay_day.RMG_K.svg"
    mkdir -p "$iconset"
    for size in 16 32 128 256 512
    do
        rsvg-convert -w "$size" -h "$size" "$icon_svg" -o "$iconset/icon_${size}x${size}.png"
        rsvg-convert -w "$((size * 2))" -h "$((size * 2))" "$icon_svg" -o "$iconset/icon_${size}x${size}@2x.png"
    done
    iconutil -c icns "$iconset" -o "$contents/Resources/RMG-K.icns"
    rm -rf "$icon_dir"
else
    echo "warning: rsvg-convert not found (brew install librsvg), RMG-K.app will have no icon"
fi

# 8. code signing, inside-out
echo "==> Signing with identity: $identity"
sign_args=(--force --sign "$identity")
if [ "$identity" != "-" ]
then
    sign_args+=(--options runtime --timestamp)
fi

# loose binaries first (plugins, core, dylibs, Qt plugins)
while IFS= read -r -d '' f
do
    [ "$f" = "$contents/MacOS/RMG-K" ] && continue
    is_mach_o "$f" || continue
    codesign "${sign_args[@]}" "$f"
done < <(find "$contents" -type f -not -path "*.framework/*" -print0)

# then the frameworks
while IFS= read -r -d '' framework
do
    codesign "${sign_args[@]}" "$framework"
done < <(find "$frameworks" -maxdepth 1 -name "*.framework" -print0)

# and finally the app itself, with the JIT entitlement
codesign "${sign_args[@]}" --entitlements "$script_dir/RMG-K.entitlements" "$app"
codesign --verify --deep --strict --verbose=2 "$app"

# 9. optional .dmg
if [ "${CREATE_DMG:-0}" = "1" ]
then
    dmg="$out_dir/RMG-K-macOS-$(uname -m)-$version.dmg"
    staging="$(mktemp -d)"
    cp -R "$app" "$staging/"
    ln -s /Applications "$staging/Applications"
    rm -f "$dmg"
    hdiutil create -volname "RMG-K" -srcfolder "$staging" -ov -format UDZO "$dmg"
    rm -rf "$staging"
    if [ "$identity" != "-" ]
    then
        codesign --force --sign "$identity" --timestamp "$dmg"
    fi
    echo "==> Created $dmg"
fi

echo "==> Done: $app"
