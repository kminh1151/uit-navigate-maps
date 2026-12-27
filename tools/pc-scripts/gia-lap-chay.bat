@echo off
rem Bat may ao Android "mhx" (cua so rieng) va cho khoi dong xong. Log: gia-lap-chay.log
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "ANDROID_HOME=%ROOT%android-sdk"
set "ANDROID_SDK_ROOT=%ROOT%android-sdk"
set "ANDROID_AVD_HOME=%ROOT%android-avd"
set "ADB=%ROOT%android-sdk\platform-tools\adb.exe"
set "LOG=%~dp0gia-lap-chay.log"
echo bat dau %date% %time% > "%LOG%"
"%ADB%" start-server >> "%LOG%" 2>&1
start "Gia lap Android" /min "%ANDROID_HOME%\emulator\emulator.exe" -avd mhx -no-snapshot-save -no-audio -no-boot-anim -gpu auto -memory 3072
set /a n=0
:cho
timeout /t 5 /nobreak >nul
set /a n+=1
set "BOOT="
for /f %%b in ('"%ADB%" -e shell getprop sys.boot_completed 2^>nul') do set "BOOT=%%b"
if "%BOOT%"=="1" goto xong
if %n% lss 60 goto cho
echo [FAILED] may ao chua khoi dong sau 5 phut >> "%LOG%"
"%ADB%" devices -l >> "%LOG%" 2>&1
exit /b 1
:xong
"%ADB%" devices -l >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global window_animation_scale 0 >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global transition_animation_scale 0 >> "%LOG%" 2>&1
"%ADB%" -e shell settings put global animator_duration_scale 0 >> "%LOG%" 2>&1
"%ADB%" -e shell wm size >> "%LOG%" 2>&1
echo [XONG] sau %n% lan cho - %date% %time% >> "%LOG%"
