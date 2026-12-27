@echo off
rem Quay video demo app tren may ao: bat may ao -> cai ban trinh dien -> quay man hinh trong luc tu bam qua cac trang -> anh-app\demo-app.mp4
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "ADB=%ROOT%android-sdk\platform-tools\adb.exe"
set "LOG=%~dp0quay-video.log"
set "OUT=%~dp0anh-app"
set "PKG=vn.edu.uit.smart_mirror"
if not exist "%OUT%" mkdir "%OUT%"
echo bat dau %date% %time% > "%LOG%"
"%ADB%" -e get-state >nul 2>&1 || call "%~dp0gia-lap-chay.bat"
set "LOG=%~dp0quay-video.log"
"%ADB%" -e uninstall %PKG% >> "%LOG%" 2>&1
"%ADB%" -e install -r "%~dp0ManHinhXe-trinhdien.apk" >> "%LOG%" 2>&1 || goto loi
for %%p in (BLUETOOTH_SCAN BLUETOOTH_CONNECT ACCESS_FINE_LOCATION ACCESS_COARSE_LOCATION SEND_SMS CALL_PHONE READ_PHONE_STATE NEARBY_WIFI_DEVICES POST_NOTIFICATIONS) do "%ADB%" -e shell pm grant %PKG% android.permission.%%p >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global window_animation_scale 1 >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global transition_animation_scale 1 >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global animator_duration_scale 1 >> "%LOG%" 2>&1
"%ADB%" -e shell input keyevent 3
timeout /t 2 /nobreak >nul
"%ADB%" -e shell rm -f /sdcard/demo.mp4
start "" /b "%ADB%" -e shell screenrecord --time-limit 150 --bit-rate 6000000 /sdcard/demo.mp4
timeout /t 1 /nobreak >nul
"%ADB%" -e shell input swipe 540 2000 540 600 300
timeout /t 3 /nobreak >nul
"%ADB%" -e shell monkey -p %PKG% -c android.intent.category.LAUNCHER 1 >> "%LOG%" 2>&1
timeout /t 4 /nobreak >nul
for /f "usebackq eol=# delims=" %%L in ("%~dp0adb-video.txt") do call :lenh %%L
"%ADB%" -e shell pkill -2 screenrecord >> "%LOG%" 2>&1
timeout /t 4 /nobreak >nul
"%ADB%" -e pull /sdcard/demo.mp4 "%OUT%\demo-app.mp4" >> "%LOG%" 2>&1 || goto loi
"%ADB%" -e emu kill >> "%LOG%" 2>&1
echo [XONG] %date% %time% >> "%LOG%"
exit /b 0
:lenh
if "%1"=="sleep" ( timeout /t %2 /nobreak >nul & goto :eof )
echo adb %* >> "%LOG%"
"%ADB%" -e %* >> "%LOG%" 2>&1
goto :eof
:loi
echo [FAILED] %date% %time% >> "%LOG%"
exit /b 1
