#!/bin/sh
# The whole Android build: engine, Projucer project, Gradle. Leaves the APK in Builds/Android/app/build/outputs/apk.
#   PROJUCER=/path/to/Projucer ANDROID_SDK=/opt/android ./android/build-apk.sh
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
SDK=${ANDROID_SDK:-/opt/android}
"$HERE/android/patch-juce.sh"
"$HERE/android/build-engine.sh"
${PROJUCER:-Projucer} --resave "$HERE/Euclid.jucer"
echo "sdk.dir=$SDK" > "$HERE/Builds/Android/local.properties"
# (JUCE writes its files' whole paths into the library: they begin at the project, not at the folder it was built in)
sed -i '/^project(/a add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")' "$HERE/Builds/Android/app/CMakeLists.txt"; grep -q '^add_compile_options("-ffile-prefix-map' "$HERE/Builds/Android/app/CMakeLists.txt"
cd "$HERE/Builds/Android"
./gradlew assembleRelease_Release -x lintVitalAnalyzeRelease_Release -x lintVitalReportRelease_Release -x lintVitalRelease_Release
ls -la app/build/outputs/apk/release_/release/*.apk
