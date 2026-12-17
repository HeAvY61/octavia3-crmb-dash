@echo off
rem Plays an old capture as if you were driving now. Double-click: the newest one; or drop a file on it.
title Octavia3 PC - redare / playback
set PYTHONDONTWRITEBYTECODE=1
set PY=python
where py >nul 2>nul && set PY=py -3
%PY% "%~dp0..\app\panel.py" --play %*
if errorlevel 1 pause
