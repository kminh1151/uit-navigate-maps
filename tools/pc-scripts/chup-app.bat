@echo off
rem Chup anh tat ca cac tab app (ban trinh dien) tren may ao -> anh-app\v2\*.png. Log: chup-app.log
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "ADB=%ROOT%android-sdk\platform-tools\adb.exe"
set "PKG=vn.edu.uit.smart_mirror"
set "OUT=%~dp0anh-app\v2"
if not exist "%OUT%" mkdir "%OUT%"
set "CLOG=%~dp0chup-app.log"
echo bat dau %date% %time% > "%CLOG%"
"%ADB%" -e get-state >nul 2>&1 || call "%~dp0gia-lap-chay.bat"
"%ADB%" -e uninstall %PKG% >> "%CLOG%" 2>&1
"%ADB%" -e install -r "%~dp0ManHinhXe-trinhdien.apk" >> "%CLOG%" 2>&1 || goto loi
for %%p in (BLUETOOTH_SCAN BLUETOOTH_CONNECT ACCESS_FINE_LOCATION ACCESS_COARSE_LOCATION SEND_SMS CALL_PHONE NEARBY_WIFI_DEVICES POST_NOTIFICATIONS) do "%ADB%" -e shell pm grant %PKG% android.permission.%%p >> "%CLOG%" 2>&1
"%ADB%" -e shell monkey -p %PKG% -c android.intent.category.LAUNCHER 1 >> "%CLOG%" 2>&1
timeout /t 7 /nobreak >nul
call :cap 01_thiet_bi
"%ADB%" -e shell input swipe 540 1800 540 700 600
timeout /t 2 /nobreak >nul
call :cap 02_thiet_bi_duoi
"%ADB%" -e shell input tap 320 2212
timeout /t 3 /nobreak >nul
call :cap 03_di_dau_10_o
"%ADB%" -e shell input tap 918 1512
timeout /t 2 /nobreak >nul
"%ADB%" -e shell input text "cho"
timeout /t 3 /nobreak >nul
call :cap 04_tim_dia_diem
"%ADB%" -e shell input keyevent 4
timeout /t 1 /nobreak >nul
"%ADB%" -e shell input keyevent 4
timeout /t 2 /nobreak >nul
"%ADB%" -e shell input tap 540 2212
timeout /t 3 /nobreak >nul
call :cap 05_ban_do
"%ADB%" -e shell input swipe 540 1800 540 700 600
timeout /t 2 /nobreak >nul
call :cap 06_ban_do_duoi
"%ADB%" -e shell input tap 755 2212
timeout /t 3 /nobreak >nul
call :cap 07_nguoi_than
"%ADB%" -e shell input tap 970 2212
timeout /t 3 /nobreak >nul
call :cap 08_cai_dat
"%ADB%" -e shell input swipe 540 1800 540 600 600
timeout /t 2 /nobreak >nul
call :cap 09_cai_dat_duoi
"%ADB%" -e shell input tap 105 2212
timeout /t 3 /nobreak >nul
"%ADB%" -e shell input swipe 540 700 540 1800 600
timeout /t 2 /nobreak >nul
"%ADB%" -e shell input tap 327 1391
timeout /t 3 /nobreak >nul
call :cap 10_canh_bao_nga
timeout /t 2 /nobreak >nul
"%ADB%" -e emu kill >> "%CLOG%" 2>&1
echo [XONG] %date% %time% >> "%CLOG%"
exit /b 0
:cap
"%ADB%" -e exec-out screencap -p > "%OUT%\%1.png"
echo chup %1 >> "%CLOG%"
goto :eof
:loi
echo [FAILED] %date% %time% >> "%CLOG%"
exit /b 1
