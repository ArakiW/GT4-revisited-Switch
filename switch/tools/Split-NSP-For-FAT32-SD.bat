@echo off
setlocal
chcp 65001 >nul
if "%~1"=="" (
    echo Drag and drop GT4-Revisited-Switch-v0.2.1-AllInOne.nsp onto this .bat file!
    echo 请将大 NSP 文件拖拽到本批处理文件上即可拆分为 FAT32 兼容分卷文件夹。
    pause
    exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Split-NSP-For-FAT32-SD.ps1" -NspPath "%~1"
pause
