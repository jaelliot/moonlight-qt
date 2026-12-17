# This script requires create-dmg to be installed from https://github.com/sindresorhus/create-dmg
BUILD_CONFIG=$1
BUILD_ARCH=${RENDERSEAT_MAC_ARCH:-arm64}

fail()
{
	echo "$1" 1>&2
	exit 1
}

if [ "$BUILD_CONFIG" != "Debug" ] && [ "$BUILD_CONFIG" != "Release" ]; then
  fail "Invalid build configuration - expected 'Debug' or 'Release'"
fi
case "$BUILD_ARCH" in
  arm64) APPLE_ARCHS=arm64 ;;
  universal) APPLE_ARCHS="x86_64 arm64" ;;
  *) fail "RENDERSEAT_MAC_ARCH must be arm64 or universal" ;;
esac

BUILD_ROOT=$PWD/build
SOURCE_ROOT=$PWD
BUILD_FOLDER=$BUILD_ROOT/build-$BUILD_CONFIG
INSTALLER_FOLDER=$BUILD_ROOT/installer-$BUILD_CONFIG

if [ -n "$CI_VERSION" ]; then
  VERSION=$CI_VERSION
else
  VERSION=$(cat "$SOURCE_ROOT/app/version.txt")
fi
BUILD_REVISION=${RENDERSEAT_BUILD_REVISION:-$(git rev-parse --short=12 HEAD)} || fail "Set RENDERSEAT_BUILD_REVISION or build from a Git checkout"
case "$BUILD_REVISION" in
  ''|*[!a-zA-Z0-9._-]*) fail "Invalid RenderSeat build revision" ;;
esac

if [ "$SIGNING_PROVIDER_SHORTNAME" == "" ]; then
  SIGNING_PROVIDER_SHORTNAME=$SIGNING_IDENTITY
fi
if [ "$SIGNING_IDENTITY" == "" ]; then
  SIGNING_IDENTITY=$SIGNING_PROVIDER_SHORTNAME
fi

[ "$SIGNING_IDENTITY" == "" ] || git diff-index --quiet HEAD -- || fail "Signed release builds must not have unstaged changes!"

echo Updating dependencies
python3 "$SOURCE_ROOT/setup-deps.py" || fail "Dependency setup failed"

echo Cleaning output directories
rm -rf "$BUILD_FOLDER" "$INSTALLER_FOLDER"
mkdir -p "$BUILD_FOLDER" "$INSTALLER_FOLDER" || fail "Could not create build directories"

# Enable LTO for official builds
export CFLAGS=-flto=thin
export CXXFLAGS=-flto=thin
export LDFLAGS=-flto=thin

echo Configuring the project
pushd "$BUILD_FOLDER"
qmake "$SOURCE_ROOT/moonlight-qt.pro" QMAKE_APPLE_DEVICE_ARCHS="$APPLE_ARCHS" RENDERSEAT_BUILD_REVISION="$BUILD_REVISION" || fail "Qmake failed!"
popd

echo Compiling Moonlight in $BUILD_CONFIG configuration
pushd "$BUILD_FOLDER"
make -j$(sysctl -n hw.logicalcpu) $(echo "$BUILD_CONFIG" | tr '[:upper:]' '[:lower:]') || fail "Make failed!"
popd

echo Saving dSYM file
pushd "$BUILD_FOLDER"
dsymutil app/Moonlight.app/Contents/MacOS/Moonlight -o "RenderSeat-$VERSION.dsym" || fail "dSYM creation failed!"
cp -R "RenderSeat-$VERSION.dsym" "$INSTALLER_FOLDER" || fail "dSYM copy failed!"
popd

echo Creating app bundle
EXTRA_ARGS=()
if [ "$BUILD_CONFIG" == "Debug" ]; then EXTRA_ARGS+=(-use-debug-libs); fi
macdeployqt "$BUILD_FOLDER/app/Moonlight.app" "${EXTRA_ARGS[@]}" "-qmldir=$SOURCE_ROOT/app/gui" -appstore-compliant || fail "macdeployqt failed!"

echo Removing dSYM files from app bundle
find "$BUILD_FOLDER/app/Moonlight.app/" -name '*.dSYM' -prune -exec rm -rf {} +

APP_BUNDLE="$BUILD_FOLDER/app/RenderSeat.app"
mv "$BUILD_FOLDER/app/Moonlight.app" "$APP_BUNDLE" || fail "Could not name the application bundle"

if [ "$SIGNING_IDENTITY" != "" ]; then
  echo Signing app bundle
  codesign --force --deep --options runtime --timestamp --sign "$SIGNING_IDENTITY" "$APP_BUNDLE" || fail "Signing failed!"
fi

echo Creating DMG
if [ "$SIGNING_IDENTITY" != "" ]; then
  create-dmg "$APP_BUNDLE" "$INSTALLER_FOLDER" --identity="$SIGNING_IDENTITY" --dmg-title=RenderSeat --no-version-in-filename || fail "create-dmg failed!"
else
  create-dmg "$APP_BUNDLE" "$INSTALLER_FOLDER" --dmg-title=RenderSeat --no-version-in-filename
  case $? in
    0) ;;
    2) ;;
    *) fail "create-dmg failed!";;
  esac
fi

set -- "$INSTALLER_FOLDER"/*.dmg
[ "$#" -eq 1 ] && [ -f "$1" ] || fail "Expected one installer disk image"
DMG_PATH="$INSTALLER_FOLDER/RenderSeat-$VERSION-$BUILD_REVISION-macos-$BUILD_ARCH.dmg"
mv "$1" "$DMG_PATH" || fail "Could not name the installer disk image"

if [ "$NOTARY_KEYCHAIN_PROFILE" != "" ]; then
  echo Uploading to App Notary service
  xcrun notarytool submit --keychain-profile "$NOTARY_KEYCHAIN_PROFILE" --wait "$DMG_PATH" || fail "Notary submission failed"

  echo Stapling notary ticket to DMG
  xcrun stapler staple -v "$DMG_PATH" || fail "Notary ticket stapling failed!"
fi

echo Build successful
