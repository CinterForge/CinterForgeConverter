$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
& python (Join-Path $root 'build/shared/lifecycle.py') build win @args
exit $LASTEXITCODE
