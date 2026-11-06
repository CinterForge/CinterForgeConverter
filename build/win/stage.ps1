$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
& python (Join-Path $root 'build/shared/lifecycle.py') stage win @args
exit $LASTEXITCODE
