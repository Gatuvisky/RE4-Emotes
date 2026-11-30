@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title RE4 Emotes - Compilacao Win32 / Visual Studio 2026

echo ===============================================
echo RE4 EMOTES - FASE 11.7 DIAGNOSTICO - COMPILACAO WIN32
 echo Visual Studio 2026 / MSVC v145
 echo ===============================================
echo.
echo Este script NAO modifica a pasta build antiga.
echo Ele usa uma nova pasta: build_vs2026
echo.

if not exist "CMakeLists.txt" (
    echo ERRO: CMakeLists.txt nao encontrado nesta pasta.
    echo Coloque este .cmd na mesma pasta que CMakeLists.txt.
    goto :falha
)

set "CMAKE_EXE=cmake"
if exist "%ProgramFiles%\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
    set "CMAKE_EXE=%ProgramFiles%\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
)

"%CMAKE_EXE%" --version >nul 2>&1
if errorlevel 1 (
    echo ERRO: CMake nao foi encontrado.
    echo Verifique a instalacao do Visual Studio 2026 e do CMake.
    goto :falha
)

set "BUILD_DIR=%CD%\build_vs2026"
echo [1/2] Configurando VS 2026, arquitetura Win32, toolset v145...
"%CMAKE_EXE%" -S "%CD%" -B "%BUILD_DIR%" -G "Visual Studio 18 2026" -A Win32 -T v145
if errorlevel 1 (
    echo.
    echo Falha na configuracao. Confira se MSVC v145 x86/x64 esta instalado
    echo e se CMakeLists.txt nao fixa v143 em outra configuracao.
    goto :falha
)

echo.
echo [2/2] Compilando a configuracao Release...
"%CMAKE_EXE%" --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 goto :falha

echo.
echo COMPILACAO CONCLUIDA.
echo Procurando xinput1_3.dll dentro de build_vs2026:
where /r "%BUILD_DIR%" xinput1_3.dll 2>nul
if errorlevel 1 echo Nao localizada com esse nome. Verifique o nome do alvo gerado pelo CMake.
echo.
echo Por seguranca, NAO foi copiada nenhuma DLL para a pasta do jogo.
pause
exit /b 0

:falha
echo.
echo A compilacao nao foi concluida. Envie a mensagem de erro completa.
pause
exit /b 1
