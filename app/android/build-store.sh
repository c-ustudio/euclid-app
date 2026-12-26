#!/bin/sh
# Google Play's version: an app bundle (.aab) for Android 16, not signed yet (that comes after, with your own key).
#   PROJUCER=/path/to/Projucer ANDROID_SDK=/opt/android ./android/build-store.sh
#   STORE_ID=studio.cu.euclid.store ./android/build-store.sh      a copy to try beside the real one, called "Euclid Store"
# Everything comes from Euclid.jucer, the version code too: it's in that one place, and must go up with every upload.
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
SDK=${ANDROID_SDK:-/opt/android}; NDK=${ANDROID_NDK:-$SDK/ndk/26.2.11394342}
OUT="$HERE/Builds/Store"; P="$OUT/Android"
"$HERE/android/patch-juce.sh"
"$HERE/android/build-engine.sh"
CODE=$(python3 "$HERE/android/store.py" "$HERE" "$OUT")
${PROJUCER:-Projucer} --resave "$OUT/EuclidStore.jucer"
echo "sdk.dir=$SDK" > "$P/local.properties"
# (JUCE writes its files' whole paths into the library: they begin at the project, not at the folder it was built in)
sed -i '/^project(/a add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")' "$P/app/CMakeLists.txt"; grep -q '^add_compile_options("-ffile-prefix-map' "$P/app/CMakeLists.txt"
G="$P/app/build.gradle"; M="$P/app/src/main/AndroidManifest.xml"
# no key at all in this project: the bundle comes out unsigned
sed -i '/signingConfigs {/,/^    }/d; /signingConfig signingConfigs/d' "$G"
if grep -qi "signingConfig\|keystore" "$G"; then echo "there's still a key in $G"; exit 1; fi
# (JUCE adds this one wherever there's the internet: only Link needed it)
sed -i '/CHANGE_WIFI_MULTICAST_STATE/d' "$M"
NAME=Euclid
if [ -n "$STORE_ID" ]; then
  NAME=$STORE_ID
  sed -i "s/applicationId \"studio.cu.euclid\"/applicationId \"$STORE_ID\"/" "$G"
  sed -i "s/studio.cu.euclid.sharingcontentprovider/$STORE_ID.sharingcontentprovider/" "$M"
  sed -i 's#\(<string name="app_name">\)[^<]*#\1Euclid Store#' $(grep -rl app_name "$P"/app/src/*/res)
fi
(cd "$P" && ./gradlew bundleRelease_Release -x lintVitalAnalyzeRelease_Release -x lintVitalReportRelease_Release -x lintVitalRelease_Release)
V=$(sed -n 's/^ *version="\([^"]*\)".*/\1/p' "$HERE/Euclid.jucer" | head -1)
A="$OUT/$NAME-$V-$CODE.aab"; cp "$P/app/build/outputs/bundle/release_Release/app-release_-release.aab" "$A"
# what Google asks for: every library made for 16 KB pages, and put on a 16 KB boundary in the APKs made from this; and no Link in ours
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; unzip -q "$A" 'base/lib/*' BundleConfig.pb -d "$T"
python3 -c "import sys; sys.exit(b'\x08\x01\x10\x02' not in open(sys.argv[1], 'rb').read())" "$T/BundleConfig.pb" || { echo "the bundle doesn't ask for 16 KB boundaries (the Android plugin must be 8.5.1 or later)"; exit 1; }
for so in $(find "$T" -name '*.so'); do
  "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-objdump -p "$so" | awk -v n="${so#"$T"/}" '/LOAD/{ print n, $0; if ($NF != "2**14") bad = 1 } END{ exit bad }' || { echo "not made for 16 KB pages: $so"; exit 1; }
  if grep -aqE "7ableton|_asdp_v|_link_v" "$so"; then echo "Link is in $so"; exit 1; fi   # (its classes and its messages; "Ableton Live" is JUCE's list of hosts)
done
ls -la "$A"
