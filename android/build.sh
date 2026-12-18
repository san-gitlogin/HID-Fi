#!/usr/bin/env bash
# Builds HID-Fi Pocket for Android with Google's SDK tools alone - no Gradle, no libraries (docs/DECISIONS.md D-40):
#
#   android/build.sh                 # debug-signed APK (a test key kept beside the SDK) -> android/out/hidfi-pocket.apk
#   HIDFI_APK_KEYSTORE=... android/build.sh   # signed with that keystore (releases; its passwords from the environment)
#
# Needs ANDROID_HOME (the SSD's: . "/Volumes/HIDFi-Build/Android/env.sh") with platforms;android-36 and build-tools.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
: "${ANDROID_HOME:?set ANDROID_HOME (. \"/Volumes/HIDFi-Build/Android/env.sh\")}"
api=36
bt="$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)"
# Found, not assumed: on an exFAT disk sdkmanager unpacked every package one folder deeper (2026-12-18).
jar="$(find "$ANDROID_HOME/platforms/android-$api" -name android.jar 2>/dev/null | head -1)"
[ -n "$jar" ] || { echo "no android.jar for API $api - sdkmanager \"platforms;android-$api\""; exit 1; }
version_name="${HIDFI_APK_VERSION:-0.1.0}"
version_code="${HIDFI_APK_CODE:-1}"
out="$here/out"; work="$out/work"
rm -rf "$work"; mkdir -p "$work/res" "$work/classes" "$work/dex"

# Resources, then the manifest with this version and the SDK levels: 26 (Android 8) to 36.
"$bt/aapt2" compile --dir "$here/res" -o "$work/res/res.zip"
"$bt/aapt2" link -o "$work/base.apk" -I "$jar" --manifest "$here/AndroidManifest.xml" \
  --min-sdk-version 26 --target-sdk-version $api --version-code "$version_code" --version-name "$version_name" \
  --java "$work/gen" -R "$work/res/res.zip" --auto-add-overlay
# Java 11 bytecode; d8 turns lambdas into what Android 8 runs.
javac -source 11 -target 11 -Xlint:-options -encoding UTF-8 -classpath "$jar" -d "$work/classes" \
  $(find "$here/src" "$work/gen" -name '*.java')
"$bt/d8" --min-api 26 --release --lib "$jar" --output "$work/dex" $(find "$work/classes" -name '*.class')
cp "$work/base.apk" "$work/unsigned.apk"
(cd "$work/dex" && zip -q -j "$work/unsigned.apk" classes.dex)
"$bt/zipalign" -f -p 4 "$work/unsigned.apk" "$work/aligned.apk"

if [ -n "${HIDFI_APK_KEYSTORE:-}" ]; then
  "$bt/apksigner" sign --ks "$HIDFI_APK_KEYSTORE" --ks-pass env:HIDFI_APK_KS_PASS --out "$out/hidfi-pocket.apk" "$work/aligned.apk"
else
  # A test key, never a release key: made once next to the SDK, not in the repository.
  key="$ANDROID_HOME/../hidfi-test.keystore"
  [ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass hidfi-test -keypass hidfi-test -alias test \
      -keyalg RSA -keysize 3072 -validity 3650 -dname "CN=HID-Fi test build" >/dev/null 2>&1
  "$bt/apksigner" sign --ks "$key" --ks-pass pass:hidfi-test --out "$out/hidfi-pocket.apk" "$work/aligned.apk"
fi
"$bt/apksigner" verify "$out/hidfi-pocket.apk"
echo "built $out/hidfi-pocket.apk ($(du -k "$out/hidfi-pocket.apk" | cut -f1) KB, version $version_name)"
