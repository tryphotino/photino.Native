# Compare two local Photino.Native nupkgs, excluding NuGet signatures and metadata.
param(
    [Parameter(Mandatory)][string]$Baseline,
    [Parameter(Mandatory)][string]$Candidate
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Get-RuntimeAssets([string]$Path, [switch]$CheckMac) {
    $package = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Path).Path)
    try {
        foreach ($entry in $package.Entries) {
            if ($entry.FullName -notlike 'runtimes/*/native/*') { continue }
            if (!$entry.Length) { throw "Empty asset $($entry.FullName)" }
            if ($CheckMac -and $entry.FullName -like 'runtimes/osx-*') {
                $reader = [IO.BinaryReader]::new($entry.Open())
                try {
                    # Little-endian 64-bit Mach-O, followed by CPU_TYPE_X86_64 or CPU_TYPE_ARM64.
                    $cpu = if ($entry.FullName -like 'runtimes/osx-x64/*') { 0x01000007 } else { 0x0100000c }
                    if ($reader.ReadUInt32() -ne 0xfeedfacfL -or $reader.ReadUInt32() -ne $cpu) {
                        throw "Expected a single matching architecture in $($entry.FullName)"
                    }
                } finally { $reader.Dispose() }
            }
            [pscustomobject]@{ Path = $entry.FullName; Bytes = $entry.Length; Compressed = $entry.CompressedLength }
        }
    } finally { $package.Dispose() }
}

$before = @(Get-RuntimeAssets $Baseline)
$after = @(Get-RuntimeAssets $Candidate -CheckMac)
if (!$before.Count -or (Compare-Object $before $after -Property Path -CaseSensitive)) {
    throw 'Native asset paths changed or missing'
}
foreach ($metric in 'Bytes', 'Compressed') {
    $old = ($before | Measure-Object -Property $metric -Sum).Sum
    $new = ($after | Measure-Object -Property $metric -Sum).Sum
    Write-Output "$metric $old -> $new"
    if ($new -ge $old) { throw "No reduction in $metric compared to baseline" }
}
