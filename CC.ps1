# PowerShell equivalent of ./CC for Windows hosts.
param([Parameter(Mandatory=$true)][ValidateSet('setup','build','stage','test','all')][string]$Action,
      [Parameter(Mandatory=$true)][ValidateSet('mac','linux','win','web')][string]$Platform,
      [Parameter(ValueFromRemainingArguments=$true)][string[]]$Extra)
$ErrorActionPreference = 'Stop'
$entry = Join-Path $PSScriptRoot 'build/shared/lifecycle.py'
& python $entry $Action $Platform @Extra
exit $LASTEXITCODE
