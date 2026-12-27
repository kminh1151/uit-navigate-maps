@echo off
rem Build ban trinh dien + chup thu man hinh "Di dau" tren may ao (lay toa do cho kich ban video). Log: quay-thu.log
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "JAVA_HOME=%ROOT%jdk17"
set "ANDROID_HOME=%ROOT%android-sdk"
set "ANDROID_SDK_ROOT=%ROOT%android-sdk"
set "PUB_CACHE=%ROOT%pub-cache"
set "GRADLE_USER_HOME=%USERPROFILE%\.gradle"
set "PATH=%ROOT%git\cmd;%ROOT%flutter\bin;%ROOT%jdk17\bin;%ROOT%android-sdk\platform-tools;%PATH%"
set "ADB=%ROOT%android-sdk\platform-tools\adb.exe"
set "PKG=vn.edu.uit.smart_mirror"
set "OUT=%~dp0anh-app"
if not exist "%OUT%" mkdir "%OUT%"
set "TLOG=%~dp0quay-thu.log"
echo bat dau %date% %time% > "%TLOG%"
cd /d "%~dp0ManHinhXe_v6\app" || goto loi
call flutter build apk --release --dart-define=DEMO=true >> "%TLOG%" 2>&1 || goto loi
copy /Y build\app\outputs\flutter-apk\app-release.apk "%~dp0ManHinhXe-trinhdien.apk" >nul || goto loi
echo [BUILD OK] %time% >> "%TLOG%"
"%ADB%" -e get-state >nul 2>&1 || call "%~dp0gia-lap-chay.bat"
set "LOG=%TLOG%"
"%ADB%" -e uninstall %PKG% >> "%TLOG%" 2>&1
"%ADB%" -e install -r "%~dp0ManHinhXe-trinhdien.apk" >> "%TLOG%" 2>&1 || goto loi
for %%p in (BLUETOOTH_SCAN BLUETOOTH_CONNECT ACCESS_FINE_LOCATION ACCESS_COARSE_LOCATION SEND_SMS CALL_PHONE NEARBY_WIFI_DEVICES POST_NOTIFICATIONS) do "%ADB%" -e shell pm grant %PKG% android.permission.%%p >> "%TLOG%" 2>&1
"%ADB%" -e shell monkey -p %PKG% -c android.intent.category.LAUNCHER 1 >> "%TLOG%" 2>&1
timeout /t 6 /nobreak >nul
"%ADB%" -e shell input tap 320 2212
timeout /t 3 /nobreak >nul
"%ADB%" -e exec-out screencap -p > "%OUT%\thu1.png"
"%ADB%" -e shell input swipe 540 1800 540 600 600
timeout /t 2 /nobreak >nul
"%ADB%" -e exec-out screencap -p > "%OUT%\thu2.png"
"%ADB%" -e shell input swipe 540 1800 540 300 600
timeout /t 2 /nobreak >nul
"%ADB%" -e exec-out screencap -p > "%OUT%\thu3.png"
echo [XONG] %date% %time% >> "%TLOG%"
exit /b 0
:loi
echo [FAILED] %date% %time% >> "%TLOG%"
exit /b 1
