@echo off
cd /D %~pd0
..\tools\generate_patches.py

wmake.py -m ..\makefile.am


