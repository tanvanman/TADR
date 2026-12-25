# Builds the TA Demo Recorder for the mods, with Delphi 7. See README.md.
#
#   .\build_recorder.ps1 [version] [-Only config,...] [-Delphi <Bin folder>] [-Test]
#
# DLLs, VERSION and manifest.csv go to dist\ and are committed; CI only packages them.
# Object files and symbol maps go to output\, which git ignores.

[CmdletBinding()]
param(
  [Parameter(Position = 0)][string]$Version,
  [string[]]$Only,
  [string]$Delphi = 'C:\Program Files (x86)\Borland\Delphi7\Bin',
  [switch]$Test
)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

$dcc32  = Join-Path $Delphi 'dcc32.exe'
$brcc32 = Join-Path $Delphi 'brcc32.exe'
foreach ($t in @($dcc32, $brcc32)) {
  if (-not (Test-Path -LiteralPath $t)) { throw "Missing Delphi 7 tool: $t (use -Delphi)" }
}

# Compiler switches from Dplayx.dof, with -$O+ for release and -$C- because Assert puts the full
# path of its source file in the DLL. -$Q+ and -$R+ stay on: TA_MemoryLocations.pas does not
# compile without them. Nor does it without -DIsTesting.
$opts = @('-$A8','-$B-','-$C-','-$D+','-$G+','-$H+','-$I+','-$J+','-$L+','-$M-',
          '-$O+','-$P+','-$Q+','-$R+','-$T-','-$U-','-$V+','-$W+','-$X+','-$YD','-$Z1')
$defs = @('-DIsTesting', '-DFeatureSet416')

function Invoke-Dcc32 {
  param([string[]]$Arguments, [string]$What)
  $log = & $dcc32 @Arguments
  if ($LASTEXITCODE -ne 0) {
    $log | Where-Object { $_ -match '\s(Error|Fatal):' } | Select-Object -First 5 | Write-Host
    throw "dcc32 failed for $What (exit $LASTEXITCODE)"
  }
}

if ($Test) {
  $out = Join-Path $PSScriptRoot 'output\tests'
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  $units = (@('.', 'TAMem', 'plugins', 'packets', 'netmsgHandling') |
            ForEach-Object { Join-Path $PSScriptRoot $_ }) -join ';'
  $failed = 0
  Push-Location -LiteralPath (Join-Path $PSScriptRoot 'tests')
  try {
    foreach ($t in Get-ChildItem -Filter *.dpr) {
      Invoke-Dcc32 -What $t.Name -Arguments (@('-B', '-CC') + $defs + @('-DModOTA') + $opts +
        @("-U$units", "-I$units", "-N$out", "-E$out", $t.Name))
      Write-Host "== $($t.BaseName)" -ForegroundColor Cyan
      & (Join-Path $out ($t.BaseName + '.exe'))
      if ($LASTEXITCODE -ne 0) { $failed++ }
    }
  } finally { Pop-Location }
  if ($failed) { throw "$failed test program(s) failed" }
  return
}

if (-not $Version) {
  $now = Get-Date
  $Version = '{0}.{1}.{2}' -f $now.Year, $now.Month, $now.Day
}
if ($Version -notmatch '^\d{4}\.\d{1,2}\.\d{1,2}(\.\d{1,5})?$') {
  throw "Version must look like 2026.8.9 or 2026.8.9.1 (got '$Version')"
}
# The file version always has four parts, like tdraw.dll's.
$verDot = $Version
if ($verDot.Split('.').Count -eq 3) { $verDot += '.0' }
$verComma = $verDot.Replace('.', ',')

# dll = the name that mod's TotalA.exe loads the recorder by
# -noenc is added to the tag: prebuilt\recorder has the builds with encryption.
$configs = @(
  [pscustomobject]@{ name='ota';        mod='OTA';        define='ModOTA';        tag='-ota';    dll='tplayx.dll' }
  [pscustomobject]@{ name='prota';      mod='ProTA';      define='ModProTA';      tag='-prota';  dll='tplayx.dll' }
  [pscustomobject]@{ name='escalation'; mod='Escalation'; define='ModEscalation'; tag='-esc';    dll='eplayx.dll' }
  [pscustomobject]@{ name='twilight';   mod='Twilight';   define='ModTwilight';   tag='-twi';    dll='tplayx.dll' }
  [pscustomobject]@{ name='mayhem';     mod='Mayhem';     define='ModMayhem';     tag='-mayhem'; dll='tplayx.dll' }
  [pscustomobject]@{ name='tazero';     mod='TA Zero';    define='ModTAZero';     tag='-zero';   dll='zplayx.dll' }
  [pscustomobject]@{ name='bta';        mod='BTA';        define='ModBTA';        tag='-bta';    dll='bplayx.dll' }
)
if ($Only) {
  $unknown = $Only | Where-Object { $configs.name -notcontains $_ }
  if ($unknown) { throw "Unknown configuration: $($unknown -join ', ')" }
}

# brcc32 puts the current time in every resource directory. Zeroing it makes the same source
# give the same bytes; Windows ignores the field.
function Clear-ResourceTimestamps {
  param([string]$Path)
  $b = [IO.File]::ReadAllBytes($Path)
  $peOff = [BitConverter]::ToInt32($b, 0x3c)
  $nSec  = [BitConverter]::ToUInt16($b, $peOff + 6)
  $optSz = [BitConverter]::ToUInt16($b, $peOff + 20)
  $rsrcPtr = $null
  for ($i = 0; $i -lt $nSec; $i++) {
    $o = $peOff + 24 + $optSz + $i * 40
    if ([Text.Encoding]::ASCII.GetString($b, $o, 8).TrimEnd([char]0) -eq '.rsrc') {
      $rsrcPtr = [BitConverter]::ToInt32($b, $o + 20)
    }
  }
  if ($null -eq $rsrcPtr) { return }
  $dirs = New-Object System.Collections.Stack
  $dirs.Push(0)
  while ($dirs.Count) {
    $d = $rsrcPtr + $dirs.Pop()
    for ($k = 4; $k -lt 8; $k++) { $b[$d + $k] = 0 }
    $n = [BitConverter]::ToUInt16($b, $d + 12) + [BitConverter]::ToUInt16($b, $d + 14)
    for ($e = 0; $e -lt $n; $e++) {
      $child = [BitConverter]::ToUInt32($b, $d + 16 + $e * 8 + 4)
      if ($child -band 0x80000000L) { $dirs.Push([int]($child -band 0x7fffffffL)) }
    }
  }
  [IO.File]::WriteAllBytes($Path, $b)
}

$dist     = Join-Path $PSScriptRoot 'dist'
$output   = Join-Path $PSScriptRoot 'output'
$template = Get-Content -LiteralPath 'version.rc.in' -Raw
$manifest = @()
Write-Host "TA Demo Recorder v$Version" -ForegroundColor Cyan

try {
  foreach ($c in $configs) {
    if ($Only -and $Only -notcontains $c.name) { continue }
    $work   = Join-Path $output $c.name
    $target = Join-Path $dist $c.name
    New-Item -ItemType Directory -Force -Path $work, $target | Out-Null

    $rc = $template.Replace('@VER_COMMA@', $verComma).Replace('@VER_DOT@', $verDot).
                    Replace('@VER_TAG@', "$($c.tag)-noenc").Replace('@MODNAME@', $c.mod)
    Set-Content -LiteralPath 'version.rc' -Value $rc -Encoding Ascii
    & $brcc32 version.rc | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "brcc32 failed for $($c.name)" }

    # dcc32 names its output after the project. Remove the last build's, so that it can't be
    # mistaken for this one's.
    $built = Join-Path $work 'Dplayx.dll'
    if (Test-Path -LiteralPath $built) { Remove-Item -LiteralPath $built -Force }
    Invoke-Dcc32 -What $c.name -Arguments (@('-B') + $defs + @("-D$($c.define)") + $opts +
      @('-UTAMem;plugins', '-ITAMem;plugins', "-N$work", "-E$work", '-GD', 'Dplayx.dpr'))
    Clear-ResourceTimestamps -Path $built

    $dll = Join-Path $target $c.dll
    Copy-Item -LiteralPath $built -Destination $dll -Force
    $md5  = (Get-FileHash -LiteralPath $dll -Algorithm MD5).Hash.ToLower()
    $size = (Get-Item -LiteralPath $dll).Length
    $manifest += [pscustomobject]@{
      config = $c.name; file = $c.dll; version = "$Version$($c.tag)-noenc"; bytes = $size; md5 = $md5
    }
    Write-Host ("  {0,-11} {1,-11} {2:N0} bytes  {3}" -f $c.name, $c.dll, $size, $md5)
  }
} finally {
  foreach ($f in 'version.rc', 'version.res') {
    if (Test-Path -LiteralPath $f) { Remove-Item -LiteralPath $f -Force }
  }
}

# A partial build must not describe the whole of dist\.
if ($Only) {
  Write-Host 'Built with -Only: dist\VERSION and dist\manifest.csv are unchanged. Build all seven before committing.'
} else {
  $manifest | Export-Csv -LiteralPath (Join-Path $dist 'manifest.csv') -NoTypeInformation -Encoding Ascii
  Set-Content -LiteralPath (Join-Path $dist 'VERSION') -Value $Version -Encoding Ascii
}
