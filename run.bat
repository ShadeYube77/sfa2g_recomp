@echo off
cd /d "%~dp0"
rem sfa2g.exe finds the ISO by itself (iso.txt, this folder, the folder above, or asks).
rem You can still pass a path or options, e.g.:  run.bat --windowed
sfa2g.exe %*
