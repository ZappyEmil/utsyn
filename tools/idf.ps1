# Runs idf.py for this project with the ESP-IDF in $env:IDF_PATH (default E:\esp\idf).
#   powershell -File tools\idf.ps1 build
$ErrorActionPreference = 'Continue'
if (-not $env:IDF_PATH) { $env:IDF_PATH = 'E:\esp\idf' }
if (-not $env:IDF_TOOLS_PATH -and (Test-Path 'E:\esp\tools')) { $env:IDF_TOOLS_PATH = 'E:\esp\tools' }
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
# The "python" on a fresh Windows is only a link to the store, so use the one ESP-IDF installed.
$py = Get-ChildItem "$env:IDF_TOOLS_PATH\python_env\*\Scripts" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($py) { $env:PATH = "$($py.FullName);$env:PATH" }
. "$env:IDF_PATH\export.ps1" *> $null
Set-Location (Join-Path $PSScriptRoot '..\firmware')
idf.py @args
exit $LASTEXITCODE

