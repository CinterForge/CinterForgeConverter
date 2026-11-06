$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
& python (Join-Path $root 'build/shared/lifecycle.py') setup win @args
exit $LASTEXITCODE
