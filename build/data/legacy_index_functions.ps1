# Relocated PowerShell producer functions; phase integration pending.

function Ensure-ObjaverseIndex {
  $Index = Join-Path $BuildsRoot "Databases\ObjaverseSearch\objaverse_index.db"
  if ((Test-Path -LiteralPath $Index -PathType Leaf) -and (Get-Item -LiteralPath $Index).Length -gt 4096) {
    Write-Host "[setup] Reusing existing Objaverse search index: $Index"
    return
  }
  $Builder = Join-Path $ScriptDir "indexing\build_objaverse_index.py"
  $Index = Join-Path $BuildsRoot "Databases\ObjaverseSearch\objaverse_index.db"
  if (-not (Test-Path -LiteralPath $Builder -PathType Leaf)) { throw "[setup] Objaverse index builder not found: $Builder" }
  Write-Host "[setup] Ensuring bundled Objaverse search index for IFPlayer F4."
  & $VenvPython -u $Builder
  if ($LASTEXITCODE -ne 0) { throw "[setup] Objaverse index build failed with exit code $LASTEXITCODE." }
  if (-not (Test-Path -LiteralPath $Index -PathType Leaf)) { throw "[setup] Objaverse index build did not produce: $Index" }
  $SizeMB = [Math]::Round((Get-Item -LiteralPath $Index).Length / 1MB, 1)
  Write-Host "[setup] Objaverse index ready: $Index ($SizeMB MB)"
}

function Ensure-PD12MMetadataCheckout {
  $Checkout = Join-Path $BuildsRoot "InteractiveFiction\MaintainerTools\PD12M\repo"
  $Revision = "cc777e23d7ec85bc1fb62f135b2305427917a88c"
  $Snapshot = Join-Path $ScriptDir "dlc\huggingface_snapshot_subset.py"
  if (-not (Test-Path -LiteralPath $Snapshot -PathType Leaf)) { throw "[setup] Hugging Face snapshot helper not found: $Snapshot" }
  New-Item -ItemType Directory -Force -Path $Checkout | Out-Null
  $Metadata = Join-Path $Checkout "metadata"
  $Files = if (Test-Path -LiteralPath $Metadata -PathType Container) { @(Get-ChildItem -LiteralPath $Metadata -Filter "pd12m.*.parquet" -File -ErrorAction SilentlyContinue) } else { @() }
  if ($Files.Count -ge 124) {
    Write-Host "[setup] Reusing existing PD12M metadata snapshot: $Metadata ($($Files.Count) parquet shards)"
  } else {
    $BrokenGit = Join-Path $Checkout ".git"
    if (Test-Path -LiteralPath $BrokenGit) { Remove-Item -LiteralPath $BrokenGit -Recurse -Force }
    Write-Host "[setup] Ensuring pinned PD12M metadata snapshot through the standard Hugging Face acquisition path."
    # huggingface_hub writes normal progress to stderr. Under Windows PowerShell
    # 5.1, redirecting that stream through 2>&1 promotes it to NativeCommandError
    # when the caller uses ErrorActionPreference=Stop. Match the Mac launcher:
    # let the native process own stdout/stderr and judge success by its exit code.
    & $VenvPython -u $Snapshot --repo-id "Spawning/PD12M" --repo-type dataset --revision $Revision --local-dir $Checkout --allow "metadata/*.parquet" --min-files 124
    $SnapshotExitCode = $LASTEXITCODE
    if ($SnapshotExitCode -ne 0) { throw "[setup] PD12M Hugging Face snapshot acquisition failed with exit code $SnapshotExitCode." }
    $Files = @(Get-ChildItem -LiteralPath $Metadata -Filter "pd12m.*.parquet" -File -ErrorAction Stop)
  }
  if ($Files.Count -lt 124) { throw "[setup] PD12M snapshot contains only $($Files.Count) metadata parquet files." }
  foreach ($File in $Files) {
    $Stream = [System.IO.File]::OpenRead($File.FullName)
    try {
      $Bytes = New-Object byte[] 4
      $Read = $Stream.Read($Bytes, 0, 4)
    } finally { $Stream.Dispose() }
    if ($Read -lt 4 -or [Text.Encoding]::ASCII.GetString($Bytes, 0, 4) -ne "PAR1") {
      throw "[setup] PD12M snapshot contains non-parquet payload bytes: $($File.FullName)"
    }
  }
  Write-Host "[setup] PD12M metadata snapshot ready: $Metadata ($($Files.Count) parquet shards)"
  return $Metadata
}

function Ensure-MixamoCheckout {
  $Checkout = Join-Path $BuildsRoot "InteractiveFiction\MaintainerTools\Mixamo\repo"
  $Snapshot = Join-Path $ScriptDir "dlc\huggingface_snapshot_subset.py"
  if (-not (Test-Path -LiteralPath $Snapshot -PathType Leaf)) { throw "[setup] Hugging Face snapshot helper not found: $Snapshot" }

  New-Item -ItemType Directory -Force -Path $Checkout | Out-Null
  $AnimationDir = Join-Path $Checkout "animation_motion"
  $CharacterDir = Join-Path $Checkout "character_refined_glb"
  $BrokenGit = Join-Path $Checkout ".git"
  if (Test-Path -LiteralPath $BrokenGit) {
    Write-Host "[setup] Removing legacy Mixamo Git metadata before snapshot acquisition."
    Remove-Item -LiteralPath $BrokenGit -Recurse -Force -ErrorAction SilentlyContinue
  }

  Write-Host "[setup] Ensuring Mixamo animation + character snapshot through the standard Hugging Face acquisition path."
  $SnapshotArgs = @(
    "-u", $Snapshot,
    "--repo-id", "Linzhan/Mixamo-Animations-Characters",
    "--repo-type", "dataset",
    "--revision", "main",
    "--local-dir", $Checkout,
    "--allow", "animation_motion/*.fbx",
    "--allow", "character_refined_glb/*.glb",
    "--allow", "characters.csv",
    "--allow", "animation_motion_frames.json",
    "--allow", "animation_motion_prompts.json",
    "--min-files", "2400",
    "--max-workers", "3"
  )
  & $VenvPython @SnapshotArgs | ForEach-Object { Write-Host $_ }
  $SnapshotExitCode = $LASTEXITCODE
  if ($SnapshotExitCode -ne 0) { throw "[setup] Mixamo Hugging Face snapshot acquisition failed with exit code $SnapshotExitCode." }

  $Animations = @(Get-ChildItem -LiteralPath $AnimationDir -Filter "*.fbx" -File -ErrorAction Stop)
  $Characters = @(Get-ChildItem -LiteralPath $CharacterDir -Filter "*.glb" -File -ErrorAction Stop)
  if ($Animations.Count -lt 2000) { throw "[setup] Mixamo snapshot has only $($Animations.Count) animations." }
  if ($Characters.Count -lt 50) { throw "[setup] Mixamo snapshot has only $($Characters.Count) characters." }
  Write-Host "[setup] Mixamo snapshot ready: $($Animations.Count) animations, $($Characters.Count) characters."
  return $Checkout
}

function Ensure-IFPlayerAssetIndexes {
  $ExistingPd12m = Join-Path $BuildsRoot "Databases\PD12MSearch\pd12m_index.db"
  $ExistingMixamo = Join-Path $BuildsRoot "Databases\MixamoSearch\mixamo_index.db"
  $NeedPd12m = -not ((Test-Path -LiteralPath $ExistingPd12m -PathType Leaf) -and (Get-Item -LiteralPath $ExistingPd12m).Length -gt 4096)
  $NeedMixamo = -not ((Test-Path -LiteralPath $ExistingMixamo -PathType Leaf) -and (Get-Item -LiteralPath $ExistingMixamo).Length -gt 4096)
  if (-not $NeedPd12m -and -not $NeedMixamo) {
    Write-Host "[setup] Reusing existing PD12M and Mixamo search indexes; update-data builds only missing databases."
    return
  }
  $Pd12mBuilder = Join-Path $ScriptDir "pd12mSearch\build_pd12m_index.py"
  $Pd12mIndex = Join-Path $BuildsRoot "Databases\PD12MSearch\pd12m_index.db"
  $MixamoBuilder = Join-Path $ScriptDir "mixamoSearch\build_mixamo_index.py"
  $MixamoIndex = Join-Path $BuildsRoot "Databases\MixamoSearch\mixamo_index.db"
  if (-not (Test-Path -LiteralPath $Pd12mBuilder -PathType Leaf)) { throw "[setup] PD12M search-index builder not found: $Pd12mBuilder" }
  if (-not (Test-Path -LiteralPath $MixamoBuilder -PathType Leaf)) { throw "[setup] Mixamo search-index builder not found: $MixamoBuilder" }
  $Pd12mHelp = (& $VenvPython $Pd12mBuilder --help 2>&1 | Out-String)
  if ($Pd12mHelp -notmatch "--metadata-root") { throw "[setup] PD12M index builder is stale and does not support local snapshot input: $Pd12mBuilder" }
  if ($NeedPd12m) {
    $Pd12mMetadata = Ensure-PD12MMetadataCheckout
    Write-Host "[setup] PD12M search index is missing; building it once for publication."
    & $VenvPython -u $Pd12mBuilder --metadata-root $Pd12mMetadata
    if ($LASTEXITCODE -ne 0) { throw "[setup] PD12M search-index build failed with exit code $LASTEXITCODE." }
  } else { Write-Host "[setup] Reusing existing PD12M search index: $Pd12mIndex" }
  if (-not (Test-Path -LiteralPath $Pd12mIndex -PathType Leaf)) { throw "[setup] PD12M index build did not produce: $Pd12mIndex" }
  $Pd12mSizeMB = [Math]::Round((Get-Item -LiteralPath $Pd12mIndex).Length / 1MB, 1)
  Write-Host "[setup] PD12M image index ready: $Pd12mIndex ($Pd12mSizeMB MB)"
  if ($NeedMixamo) {
    $MixamoCheckout = Ensure-MixamoCheckout
    Write-Host "[setup] Mixamo search index is missing; building it once for publication."
    & $VenvPython -u $MixamoBuilder --repo $MixamoCheckout
    if ($LASTEXITCODE -ne 0) { throw "[setup] Mixamo search-index/mirror build failed with exit code $LASTEXITCODE." }
  } else { Write-Host "[setup] Reusing existing Mixamo search index: $MixamoIndex" }
  if (-not (Test-Path -LiteralPath $MixamoIndex -PathType Leaf)) { throw "[setup] Mixamo index build did not produce: $MixamoIndex" }
  $MixamoSizeMB = [Math]::Round((Get-Item -LiteralPath $MixamoIndex).Length / 1MB, 1)
  Write-Host "[setup] Mixamo animation + character index ready: $MixamoIndex ($MixamoSizeMB MB)"
}
