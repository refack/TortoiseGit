@echo off
rem Usage: Test.bat [directory of GitWCRev.exe]
set BIN=%~1
if "%BIN%"=="" set BIN=..\..\build\debug\bin
"%BIN%\GitWCRev" . Test.tmpl Test.txt
"%BIN%\GitWCRev" . TestW.tmpl TestW.txt
pause
