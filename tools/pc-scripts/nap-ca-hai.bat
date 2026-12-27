@echo off
rem Nap node 2 (cong CH343) roi node 1 (cong USB ESP32-C3) - tu tim dung cong, khong nap nham. Log: nap-ca-hai.log
set "ROOT=%~dp0"
set "PLATFORMIO_CORE_DIR=%ROOT%platformio-core"
set "PATH=%ROOT%pio-venv\Scripts;%ROOT%python312;%ROOT%git\cmd;%PATH%"
set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
set "LOG=%ROOT%nap-ca-hai.log"
"%ROOT%pio-venv\Scripts\python.exe" "%ROOT%tim_cong.py" node2 > "%ROOT%cong-n2.txt"
"%ROOT%pio-venv\Scripts\python.exe" "%ROOT%tim_cong.py" node1 > "%ROOT%cong-n1.txt"
set /p P2=<"%ROOT%cong-n2.txt"
set /p P1=<"%ROOT%cong-n1.txt"
echo node2=%P2% node1=%P1% > "%LOG%"
if "%P2%"=="NONE" (echo [FAILED] khong thay node 2 >> "%LOG%" & goto n1)
cd /d "%ROOT%ManHinhXe_v6\firmware\node2_display" || goto n1
pio run -e node2 -t upload --upload-port %P2% > "%ROOT%nap-n2.txt" 2>&1
findstr /L /C:"[SUCCESS]" "%ROOT%nap-n2.txt" >nul && (echo NODE2 SUCCESS >> "%LOG%") || (echo NODE2 FAILED >> "%LOG%")
:n1
if "%P1%"=="NONE" (echo [FAILED] khong thay node 1 >> "%LOG%" & goto het)
cd /d "%ROOT%ManHinhXe_v6\firmware\node1_sensor" || goto het
pio run -e node1_devkitm -t upload --upload-port %P1% > "%ROOT%nap-n1.txt" 2>&1
findstr /L /C:"[SUCCESS]" "%ROOT%nap-n1.txt" >nul && (echo NODE1 SUCCESS >> "%LOG%") || (echo NODE1 FAILED >> "%LOG%")
:het
echo XONG >> "%LOG%"
exit /b 0
