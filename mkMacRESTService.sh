#!/opt/local/bin/bash

# creates a Mac .pkg installer. 

# This script is intended to be called from make mac-dist target

# any failing command aborts the build, rather than packaging and
# signing a broken application.
set -e

# ensure ~/usr/bin overrides every other TCL installation
PATH=~/usr/bin:$PATH

# check that the keychain has been unlocked
if security show-keychain-info|grep "User interaction is not allowed."; then
    echo "Unlock the keychain with security unlock-keychain"
    exit 1
fi

MAC_DIST_DIR=gui-js/build
version=`cut -f3 -d' ' minskyVersion.h|head -1|tr -d '"'`
if [ $version = '"unknown"' ]; then
    version=0.0.0.0
fi

# for some reason arch misreports x64 as i386 on Intel Macs
if [ `arch` = i386 ]; then
    target=gui-js/dist/ravel-$version-x64.dmg
else
    target=gui-js/dist/ravel-$version-`arch`.dmg
fi

# determine release or beta depending on the number of fields separated by '-' in the version string
numFields=`echo $version|tr - ' '|wc -w`
if [ $numFields -le 1 ]; then
    productName=Ravel
else
    productName=RavelBeta
fi

rewrite_dylib()
{
    local dylib=$1
    local target=$2
    if [ ! -x $MAC_DIST_DIR/${dylib##*/} ]; then
        cp -f $dylib $MAC_DIST_DIR
    fi
    chmod u+rw $MAC_DIST_DIR/${dylib##*/}
    rewrite_dylibs $MAC_DIST_DIR/${dylib##*/}
    echo "install_name_tool -change $dylib @loader_path/${dylib##*/} $target"
    install_name_tool -change $dylib @loader_path/${dylib##*/} $target
}

rewrite_dylibs()
{
    local target=$1
    echo "rewrite_dylibs $target"
    otool -L $target|grep opt/|cut -f1 -d' '|while read dylib; do
        # avoid infinite loops
        if [ "${dylib##*/}" == "${target##*/}" ]; then 
            install_name_tool -change $dylib @loader_path/${dylib##*/} $target
            continue
        else
            rewrite_dylib $dylib $target
        fi
    done
    otool -L $target|grep usr/local|cut -f1 -d' '|while read dylib; do
        rewrite_dylib $dylib $target
    done
    
    install_name_tool -id @loader_path/${target##*/} $target
}

rm -rf $MAC_DIST_DIR/*.dylib
mkdir -p $MAC_DIST_DIR

rewrite_dylibs $MAC_DIST_DIR/minskyRESTService.node
rewrite_dylibs $MAC_DIST_DIR/pyminsky.so
cp /opt/local//lib/libsoci_*.4.0.dylib $MAC_DIST_DIR/
for i in $MAC_DIST_DIR/libsoci_*.dylib; do
    rewrite_dylibs $i
done

pushd gui-js
# libravel.so expects certain dylibs in node-addons for legacy
# reasons. Once the Ravel application has moved on, then we can drop
# this, and update the expected location in the Ravel Makefile.
# make a copy here, as creating symlinks in electron-builder seems nigh on impossible
rm -rf node-addons
mkdir node-addons
pushd node-addons
ln -sf ../build/lib*.dylib .
popd
export NX_DAEMON=false # prevent hangs in the following steps
# Angular 22 uses the native sass-embedded binary by default, which
# crashes on some Macs ("Tried writing to closed dispatcher"). Use the
# pure JavaScript sass compiler instead.
export NG_BUILD_SASS_EMBEDDED=false
#npm run export:package:mac
npm run build:web
test -f dist/apps/minsky-web/index.html || { echo "web build produced no index.html" >&2; exit 1; }
npm run build:electron
# We only warrant the release of macOS we build on, so make that the
# minimum system version recorded in the app's Info.plist
# (LSMinimumSystemVersion). Electron's own value is too low. Only the
# release is used (eg 13.0.0 for 13.7.8), not the patch level. NB the
# three part version is needed, as electron-builder's command line
# parser converts a value like 13.0 into the number 13, which does not
# end up as a string in Info.plist.
minOSVersion=`sw_vers -productVersion|cut -f1 -d.`.0.0
echo "Setting minimum macOS version to $minOSVersion"
# NB on ventura, electron-builder needs to be 24.13.3 or older
npx electron-builder --config.mac.minimumSystemVersion=$minOSVersion

# Check the minimum macOS version of what has just been packaged. We
# build on the oldest macOS release the toolchain supports, and
# Electron's declared minimum is lower than what its binaries actually
# need, so check the minimum we set made it into Info.plist, and look
# at the Mach-O headers too.
# Abort if anything needs a newer macOS than this build machine, as
# the result could not be tested here.
ver_num()  # convert 13.7.8 to a comparable integer
{
    local IFS=.
    set -- $1
    echo $(( ${1:-0}*10000 + ${2:-0}*100 + ${3:-0} ))
}

macho_minos()  # print the minimum macOS version of a Mach-O binary
{
    otool -l "$1" | awk '/LC_BUILD_VERSION|LC_VERSION_MIN_MACOSX/{f=1} f&&/minos|^ +version /{print $2; exit}'
}

if [ `arch` = i386 ]; then
    appDir=dist/mac
else
    appDir=dist/mac-arm64
fi
app=`ls -d $appDir/*.app | head -1`
if [ ! -d "$app" ]; then
    echo "no application bundle found in gui-js/$appDir" >&2
    exit 1
fi
hostVersion=`sw_vers -productVersion`
echo "Checking minimum macOS versions in $app (build machine is macOS $hostVersion)"
minOSFailed=0
declaredMin=`/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$app/Contents/Info.plist" 2>/dev/null || echo unknown`
echo "  Info.plist LSMinimumSystemVersion: $declaredMin"
if [ "$declaredMin" != "$minOSVersion" ]; then
    echo "  ERROR: LSMinimumSystemVersion is not the expected $minOSVersion" >&2
    minOSFailed=1
fi
for binary in "$app/Contents/Frameworks/Electron Framework.framework/Electron Framework" \
              "$app"/Contents/MacOS/* \
              `find "$app" -name minskyRESTService.node`; do
    [ -f "$binary" ] || continue
    minos=`macho_minos "$binary"`
    [ -n "$minos" ] || continue
    echo "  ${binary#$app/}: requires macOS $minos"
    if [ `ver_num $minos` -gt `ver_num $hostVersion` ]; then
        echo "  ERROR: ${binary##*/} requires macOS $minos, which is newer than this build machine" >&2
        minOSFailed=1
    fi
done
if [ $minOSFailed -ne 0 ]; then
    exit 1
fi
popd

# npm run export step actually does the code signing. Following is for reference
#codesign -s "Developer ID Application" --options runtime --timestamp --deep $target

# notarytool is introduced from Big Sur onwards, altool has been deprecated.
if [ `sw_vers|grep ProductVersion|tr -s '\t'|cut -f2|cut -f1 -d.` -lt 11 ]; then
   xcrun altool --notarize-app --primary-bundle-id Minsky --username apple@hpcoders.com.au --password "@keychain:Minsky" --file $target
else
    # Note: use xcrun notarytool store-credentials --apple-id \
    # apple@hpcoders.com.au --team-id 3J798GK5A7 --password "...", and
    # specify "NotaryTool" as the profile id.  Password can be
    # generated at https://appleid.apple.com. You will need to
    # generate a new "application password" every time you set up a
    # new machine.
    xcrun notarytool submit $target  --keychain-profile NotaryTool  --wait
fi
   
# stapling failure is not fatal, so is excluded from "set -e"
if ! xcrun stapler staple $target; then
    echo "Manually staple with:"
    echo "xcrun stapler staple $target"
fi

exit

