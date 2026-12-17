@echo off
rem The live page of the newest capture. It does not open the board's port.
title Octavia3 PC - panou / live page
set PYTHONDONTWRITEBYTECODE=1
set PY=python
where py >nul 2>nul && set PY=py -3
%PY% "%~dp0..\app\panel.py" %*
if errorlevel 1 pause
