@echo off
rem Starts the installer. Nothing is changed on the PC outside your LeviLauncher instance.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-BedrockForge.ps1" %*
