# this script just builds one debug apk for rando
QTDIR=$HOME/Qt/6.12.1/android_arm64_v8a
export PATH=$QTDIR/bin:$PATH
if [ "$(uname)" = "Darwin" ]; then
    export JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
    SDK_ROOT="$HOME/Library/Android/sdk"
    NDK_PATH="$SDK_ROOT/ndk/30.0.16248370"
else
    SDK_ROOT="$HOME/Android/Sdk"
    NDK_PATH="$SDK_ROOT/ndk/30.0.16248370"
fi
rm -rf /tmp/r

qt-cmake \
-D QT_QMAKE_EXECUTABLE="$QTDIR/bin/qmake" \
-D ANDROID_SDK_ROOT=$SDK_ROOT \
-D ANDROID_NDK_ROOT=$NDK_PATH \
-S $HOME/git/dwyco/rando -B /tmp/r -GNinja 

#-D CMAKE_BUILD_TYPE=Release \
#-D QT_ANDROID_SIGN_APK=ON \
