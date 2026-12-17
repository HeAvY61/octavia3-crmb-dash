@echo off
rem The capture from the board (the cable on COM3, otherwise Wi-Fi) and the live page; closing the page stops everything. Another port: PORNESTE.bat --port COM5
title Octavia3 PC
mode con cols=110 lines=40
set PYTHONDONTWRITEBYTECODE=1
set PY=python
where py >nul 2>nul && set PY=py -3
%PY% "%~dp0app\capture.py" %*
if errorlevel 1 echo. & echo Captura s-a oprit cu o eroare, vezi mai sus. / The capture stopped with an error, see above. & pause
