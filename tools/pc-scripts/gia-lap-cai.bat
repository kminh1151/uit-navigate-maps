@echo off
rem Cai trinh gia lap Android (emulator + anh he dieu hanh Android 14) vao android-sdk rieng cua do an. Khong sua cai dat Windows.
set "ROOT=C:\SMDev\"
if not exist "%ROOT%" set "ROOT=%~dp0"
set "JAVA_HOME=%ROOT%jdk17"
set "ANDROID_HOME=%ROOT%android-sdk"
set "ANDROID_SDK_ROOT=%ROOT%android-sdk"
set "ANDROID_AVD_HOME=%ROOT%android-avd"
set "PATH=%ROOT%jdk17\bin;%ROOT%android-sdk\platform-tools;%PATH%"
set "LOG=%~dp0gia-lap-cai.log"
echo bat dau %date% %time% > "%LOG%"
echo ROOT=%ROOT% >> "%LOG%"
set "SDKM="
for /r "%ANDROID_HOME%\cmdline-tools" %%f in (sdkmanager.bat) do if exist "%%f" set "SDKM=%%f"
set "AVDM="
for /r "%ANDROID_HOME%\cmdline-tools" %%f in (avdmanager.bat) do if exist "%%f" set "AVDM=%%f"
echo SDKM=%SDKM% >> "%LOG%"
echo AVDM=%AVDM% >> "%LOG%"
echo ===== Kiem tra ao hoa CPU ===== >> "%LOG%"
systeminfo | findstr /i /c:"Hyper-V" /c:"Virtualization" /c:"hypervisor" >> "%LOG%" 2>&1
echo ===== Chap nhan giay phep ===== >> "%LOG%"
(for /l %%i in (1,1,40) do @echo y) | call "%SDKM%" --sdk_root="%ANDROID_HOME%" --licenses >> "%LOG%" 2>&1
echo ===== Tai emulator + anh Android 14 (khoang 1,5 GB) ===== >> "%LOG%"
call "%SDKM%" --sdk_root="%ANDROID_HOME%" --install "emulator" "platform-tools" "system-images;android-34;google_apis;x86_64" >> "%LOG%" 2>&1
echo ===== emulator -accel-check ===== >> "%LOG%"
"%ANDROID_HOME%\emulator\emulator.exe" -accel-check >> "%LOG%" 2>&1
echo ===== Tao may ao mhx ===== >> "%LOG%"
if not exist "%ANDROID_AVD_HOME%" mkdir "%ANDROID_AVD_HOME%"
echo no| call "%AVDM%" create avd -n mhx -k "system-images;android-34;google_apis;x86_64" -d pixel_6 --force >> "%LOG%" 2>&1
"%ANDROID_HOME%\emulator\emulator.exe" -list-avds >> "%LOG%" 2>&1
echo [XONG] %date% %time% >> "%LOG%"
