param([switch]$SkipPython)
# Creates the project's private, pinned xboxrecomp clone and Python deps.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dep = Get-Content (Join-Path $root 'dependencies.json') -Raw | ConvertFrom-Json
$tk = Join-Path $root $dep.xboxrecomp.path
if (-not (Test-Path -LiteralPath (Join-Path $tk '.git'))) {
    # autocrlf off: git am of the local patches fails on a CRLF-converted checkout.
    & git clone -c core.autocrlf=false $dep.xboxrecomp.url $tk
    if ($LASTEXITCODE -ne 0) { throw 'git clone xboxrecomp failed' }
}
$item = Get-Item -LiteralPath $tk -Force
if ($item.LinkType) { throw "$tk is a $($item.LinkType); CS2 needs its own clone, not a link." }
# commit = base_commit + local_patches (git am with a fixed identity, so the
# resulting sha is reproducible). Reuse it if this clone already has it.
& git -C $tk rev-parse --verify --quiet "$($dep.xboxrecomp.commit)^{commit}" | Out-Null
if ($LASTEXITCODE -eq 0) {
    & git -C $tk checkout --quiet --detach $dep.xboxrecomp.commit
    if ($LASTEXITCODE -ne 0) { throw 'checkout of pinned xboxrecomp commit failed' }
} else {
    & git -C $tk checkout --quiet --detach $dep.xboxrecomp.base_commit
    if ($LASTEXITCODE -ne 0) { throw 'checkout of base xboxrecomp commit failed' }
    $env:GIT_COMMITTER_NAME = 'CounterStrikeXB2'; $env:GIT_COMMITTER_EMAIL = 'cs2@local'
    $env:GIT_COMMITTER_DATE = '2026-11-11T06:00:00-08:00'
    foreach ($p in $dep.xboxrecomp.local_patches) {
        & git -C $tk -c core.autocrlf=false am --quiet --committer-date-is-author-date (Join-Path $root $p)
        if ($LASTEXITCODE -ne 0) { & git -C $tk am --abort; throw "local patch failed: $p" }
    }
}
$head = (& git -C $tk rev-parse HEAD).Trim()
if ($head -ne $dep.xboxrecomp.commit) { throw "toolkit HEAD $head != pin $($dep.xboxrecomp.commit)" }
$dirty = & git -C $tk status --porcelain --untracked-files=no
if ($dirty) { throw "toolkit clone has local modifications:`n$dirty" }
Write-Host "xboxrecomp pinned at $head"
# SDL3 for non-Xbox controllers: the official Visual C++ package, checked
# against its pinned SHA-256, unpacked into .deps\SDL3-<version>.
$sdl = $dep.sdl3
$sdlDir = Join-Path $root ".deps\SDL3-$($sdl.version)"
if (-not (Test-Path -LiteralPath (Join-Path $sdlDir 'include\SDL3\SDL.h'))) {
    New-Item -ItemType Directory -Force (Join-Path $root '.deps') | Out-Null
    $zip = Join-Path $root ".deps\SDL3-devel-$($sdl.version)-VC.zip"
    Invoke-WebRequest -Uri $sdl.url -OutFile $zip -UseBasicParsing
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
    if ($hash -ne $sdl.sha256) { Remove-Item -LiteralPath $zip; throw "SDL3 download hash $hash != pin $($sdl.sha256)" }
    Expand-Archive -LiteralPath $zip -DestinationPath (Join-Path $root '.deps') -Force
    Remove-Item -LiteralPath $zip
}
Write-Host "SDL3 $($sdl.version) in $sdlDir"
# The Vulkan renderer's three libraries, at their pinned commits, in .deps.
foreach ($name in 'volk', 'Vulkan-Headers', 'glslang') {
    $lib = $dep.vulkan.$name
    $dir = Join-Path $root ".deps\$name"
    if (-not (Test-Path -LiteralPath (Join-Path $dir '.git'))) {
        & git clone --quiet --no-checkout $lib.url $dir
        if ($LASTEXITCODE -ne 0) { throw "git clone failed: $($lib.url)" }
    }
    & git -C $dir -c advice.detachedHead=false checkout --quiet $lib.commit
    if ($LASTEXITCODE -ne 0) { throw "$name has no commit $($lib.commit)" }
    Write-Host "$name pinned at $($lib.commit)"
}
if (-not $SkipPython) {
    & python -m pip install --quiet --target (Join-Path $root '.deps') "capstone==$($dep.capstone)"
    if ($LASTEXITCODE -ne 0) { throw 'pip install capstone failed' }
}
