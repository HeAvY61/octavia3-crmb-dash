@echo off
rem Double-click: the newest capture. One file dropped on it: report. Two files: comparison.
title Octavia3 PC - raport / report
set PYTHONDONTWRITEBYTECODE=1
set PY=python
where py >nul 2>nul && set PY=py -3
%PY% "%~dp0..\app\analyze.py" %*
echo.
pause
