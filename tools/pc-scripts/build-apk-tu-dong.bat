@echo off
rem Build APK, tu dong (khong dung lai cho bam phim). Log: build-apk.log
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "JAVA_HOME=%ROOT%jdk17"
set "ANDROID_HOME=%ROOT%android-sdk"
set "ANDROID_SDK_ROOT=%ROOT%android-sdk"
set "PUB_CACHE=%ROOT%pub-cache"
set "GRADLE_USER_HOME=%USERPROFILE%\.gradle"
set "PATH=%ROOT%git\cmd;%ROOT%flutter\bin;%ROOT%jdk17\bin;%ROOT%android-sdk\platform-tools;%PATH%"
set "LOG=%~dp0build-apk.log"
cd /d "%~dp0ManHinhXe_v6\app" || (echo [FAILED] khong thay thu muc app > "%LOG%" & exit /b 1)
echo bat dau %date% %time% > "%LOG%"
call flutter pub get >> "%LOG%" 2>&1 || goto loi
call flutter analyze --no-fatal-infos --no-fatal-warnings >> "%LOG%" 2>&1
call flutter build apk --release >> "%LOG%" 2>&1 || goto loi
copy /Y build\app\outputs\flutter-apk\app-release.apk "%~dp0ManHinhXe.apk" >nul || goto loi
echo [SUCCESS] %date% %time% >> "%LOG%"
exit /b 0
:loi
echo [FAILED] %date% %time% >> "%LOG%"
exit /b 1
