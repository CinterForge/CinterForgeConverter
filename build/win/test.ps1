$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
& python (Join-Path $root 'build/shared/lifecycle.py') test win @args
exit $LASTEXITCODE
