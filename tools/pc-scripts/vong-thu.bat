@echo off
rem 1 vong kiem thu app: build ban trinh dien -> cai len may ao -> chay kich ban adb-lenh.txt (bam + chup man) -> anh trong thu muc anh-app
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "JAVA_HOME=%ROOT%jdk17"
set "ANDROID_HOME=%ROOT%android-sdk"
set "ANDROID_SDK_ROOT=%ROOT%android-sdk"
set "PUB_CACHE=%ROOT%pub-cache"
set "GRADLE_USER_HOME=%USERPROFILE%\.gradle"
set "PATH=%ROOT%git\cmd;%ROOT%flutter\bin;%ROOT%jdk17\bin;%ROOT%android-sdk\platform-tools;%PATH%"
set "ADB=%ROOT%android-sdk\platform-tools\adb.exe"
set "LOG=%~dp0vong-thu.log"
set "OUT=%~dp0anh-app"
set "PKG=vn.edu.uit.smart_mirror"
if not exist "%OUT%" mkdir "%OUT%"
del /q "%OUT%\*.png" 2>nul
echo bat dau %date% %time% > "%LOG%"
if "%1"=="nobuild" goto cai
cd /d "%~dp0ManHinhXe_v6\app" || goto loi
call flutter pub get >> "%LOG%" 2>&1 || goto loi
call flutter analyze --no-fatal-infos --no-fatal-warnings >> "%LOG%" 2>&1
call flutter build apk --release --dart-define=DEMO=true >> "%LOG%" 2>&1 || goto loi
copy /Y build\app\outputs\flutter-apk\app-release.apk "%~dp0ManHinhXe-trinhdien.apk" >nul || goto loi
echo [BUILD OK] %time% >> "%LOG%"
:cai
"%ADB%" -e uninstall %PKG% >> "%LOG%" 2>&1
"%ADB%" -e install -r "%~dp0ManHinhXe-trinhdien.apk" >> "%LOG%" 2>&1 || goto loi
for %%p in (BLUETOOTH_SCAN BLUETOOTH_CONNECT ACCESS_FINE_LOCATION ACCESS_COARSE_LOCATION SEND_SMS CALL_PHONE READ_PHONE_STATE NEARBY_WIFI_DEVICES POST_NOTIFICATIONS) do "%ADB%" -e shell pm grant %PKG% android.permission.%%p >> "%LOG%" 2>&1
"%ADB%" -e shell pm grant %PKG% android.permission.ACCESS_BACKGROUND_LOCATION >> "%LOG%" 2>&1
"%ADB%" -e logcat -c
"%ADB%" -e shell monkey -p %PKG% -c android.intent.category.LAUNCHER 1 >> "%LOG%" 2>&1
timeout /t 8 /nobreak >nul
echo ===== kich ban ===== >> "%LOG%"
for /f "usebackq eol=# delims=" %%L in ("%~dp0adb-lenh.txt") do call :lenh %%L
echo ===== logcat (loi Flutter) ===== >> "%LOG%"
"%ADB%" -e logcat -d -s flutter:V AndroidRuntime:E >> "%LOG%" 2>&1
echo [XONG] %date% %time% >> "%LOG%"
exit /b 0
:lenh
if "%1"=="shot" ( "%ADB%" -e exec-out screencap -p > "%OUT%\%2.png" & echo shot %2 >> "%LOG%" & goto :eof )
if "%1"=="sleep" ( timeout /t %2 /nobreak >nul & goto :eof )
echo adb %* >> "%LOG%"
"%ADB%" -e %* >> "%LOG%" 2>&1
goto :eof
:loi
echo [FAILED] %date% %time% >> "%LOG%"
exit /b 1
