# Checks and builds the app in the Linux test VM, in a container that has the Android SDK
# (nothing installed on the PC):
#   testvm.ps1 push linux -Owner hx-bridge-android <repo>\android
#   testvm.ps1 run linux -Owner hx-bridge-android 'bash ~/work/android/tools/vm-build.sh'
# The debug APK lands in ~/out.
set -euo pipefail
IMAGE="${ANDROID_IMAGE:-ghcr.io/cirruslabs/android-sdk:36}"
mkdir -p ~/out ~/.gradle-cache
docker run --rm -v "$HOME/work/android:/src" -v "$HOME/.gradle-cache:/root/.gradle" -w /src "$IMAGE" bash -c '
  chmod +x gradlew
  ./gradlew --no-daemon testDebugUnitTest lintDebug assembleDebug assembleRelease > /tmp/log 2>&1; rc=$?
  grep -E "^(w|e): |BUILD |FAILED|warning:|error:" /tmp/log | cut -c1-240
  [ $rc -eq 0 ] || tail -40 /tmp/log
  grep -hE "^ *(Error|Warning)|: (Warning|Error): " app/build/intermediates/lint_intermediate_text_report/debug/*/*.txt 2>/dev/null | head -30
  chmod -R a+rwX app/build build .gradle .kotlin 2>/dev/null
  exit $rc'
cat ~/work/android/app/build/test-results/testDebugUnitTest/*.xml | grep '<testsuite '
cp ~/work/android/app/build/outputs/apk/debug/app-debug.apk ~/out/
ls -l ~/out ~/work/android/app/build/outputs/apk/release
