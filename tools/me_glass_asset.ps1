# me_glass_asset.ps1 - builds the private Mirror's Edge glass package locally; never edits the installed source.
#   me_glass_asset.ps1 -Source <...\Effects\PX_ImpactEffects.upk> -Output <...\PXPar_ImpactEffects.upk>
# The weapon_debris system's MaxParticles/ParticleReserve 2300/300 become 3500/450 and the package gets a GUID of its own; nothing else changes (checked).
# Was tools/me_glass_asset.py: same checks, same bytes, but Windows PowerShell 5.1 is on every PC that runs the game and Python is not.
# Package layout: uncompressed ME 536/43 UE3 packages, cross-checked against UEViewer's UnPackage3.cpp (the read-only audit: tools/me_package_effects.py).
param([Parameter(Mandatory = $true)][string]$Source, [Parameter(Mandatory = $true)][string]$Output)
$ErrorActionPreference = 'Stop'

class MePackage {
    [byte[]]$Data; [int]$Pos; [string[]]$Names; [Collections.ArrayList]$Imports; [Collections.ArrayList]$Exports

    MePackage([byte[]]$data) {
        $this.Data = $data; $this.Pos = 0
        if ($this.U32() -ne [uint32]2653586369 -or $this.U32() -ne [uint32]((43 -shl 16) -bor 536)) { throw 'Unsupported package build' }   # 0x9E2A83C1, 536/43
        [void]$this.U32(); [void]$this.Str()                                   # header size, folder name
        if ($this.U32() -band 0x02000000) { throw 'Compressed package unsupported' }
        $nc = $this.U32(); $no = $this.U32(); $ec = $this.U32(); $eo = $this.U32(); $ic = $this.U32(); $io = $this.U32()
        $this.Pos = $no; $this.Names = New-Object string[] $nc
        for ($i = 0; $i -lt $nc; ++$i) { $this.Names[$i] = $this.Str(); $this.Pos += 8 }
        $this.Pos = $io; $this.Imports = New-Object Collections.ArrayList
        for ($i = 0; $i -lt $ic; ++$i) {
            [void]$this.FName(); [void]$this.FName(); $outer = $this.I32()       # package, class, outer
            [void]$this.Imports.Add(@{ name = $this.FName(); outer = $outer })
        }
        $this.Pos = $eo; $this.Exports = New-Object Collections.ArrayList
        for ($i = 0; $i -lt $ec; ++$i) {
            [void]$this.I32(); [void]$this.I32(); $outer = $this.I32()           # class, parent, outer
            $name = $this.FName(); [void]$this.I32(); $this.Pos += 8            # name, archetype, object flags
            $size = $this.I32(); $offset = $this.I32()
            $components = $this.U32()                                           # UE3 before version 543 includes the component-map array
            if ($components -gt 10000) { throw 'Invalid component map' }
            $this.Pos += $components * 12 + 4                                   # + export flags
            $generations = $this.U32()
            if ($generations -gt 100) { throw 'Invalid generation array' }
            $this.Pos += $generations * 4 + 16 + 4
            if ($size -lt 0 -or $offset -lt 0 -or $offset + $size -gt $this.Data.Length) { throw 'Invalid export payload' }
            [void]$this.Exports.Add(@{ name = $name; outer = $outer; size = $size; offset = $offset })
        }
    }

    [uint32] U32() { $v = [BitConverter]::ToUInt32($this.Data, $this.Pos); $this.Pos += 4; return $v }
    [int] I32() { $v = [BitConverter]::ToInt32($this.Data, $this.Pos); $this.Pos += 4; return $v }

    [string] Str() {
        $count = $this.I32()
        if ([Math]::Abs($count) -gt 100000) { throw 'Invalid string' }
        $size = [Math]::Abs($count); $encoding = [Text.Encoding]::GetEncoding(28591)   # Latin-1, or UTF-16LE for a negative count
        if ($count -lt 0) { $size *= 2; $encoding = [Text.Encoding]::Unicode }
        $text = $encoding.GetString($this.Data, $this.Pos, $size); $this.Pos += $size
        return $text.TrimEnd([char]0)
    }

    [string] FName() {
        $index = $this.U32(); $number = $this.U32()
        if ($index -ge $this.Names.Length) { throw 'Invalid name index' }
        if ($number) { return $this.Names[$index] + '_' + ($number - 1) }
        return $this.Names[$index]
    }

    [object] Obj([int]$index) {
        if ($index -gt 0) { return $this.Exports[$index - 1] }
        if ($index -lt 0) { return $this.Imports[-$index - 1] }
        return $null
    }

    [string] ObjPath([int]$index) {
        $parts = New-Object Collections.Generic.List[string]
        for ($n = 0; $n -lt 32; ++$n) {
            $o = $this.Obj($index)
            if ($null -eq $o) { break }
            $parts.Insert(0, $o.name); $index = $o.outer
        }
        return $parts -join '.'
    }

    [hashtable] Export([string]$path) {
        $last = $path.Substring($path.LastIndexOf('.') + 1)                    # the full path only for exports with that name: ~9000 exports
        for ($i = 1; $i -le $this.Exports.Count; ++$i) { if ($this.Exports[$i - 1].name -ceq $last -and $this.ObjPath($i) -ceq $path) { return $this.Exports[$i - 1] } }
        throw "No $path export in the package"
    }

    # the export's 4-byte IntProperty values (all the capacity checks need)
    [hashtable] Ints([hashtable]$o) {
        $this.Pos = $o.offset + 4; $end = $o.offset + $o.size; $result = @{}  # UObject net index precedes property tags
        while ($this.Pos -lt $end) {
            $label = $this.FName()
            if ($label -ceq 'None') { return $result }
            $kind = $this.FName(); $size = $this.U32(); $index = $this.U32()
            if ($kind -ceq 'StructProperty') { [void]$this.FName() }
            if ($kind -ceq 'BoolProperty') { [void]$this.U32() }                # ME's 536 build serializes tag booleans as 32-bit
            else {
                if ($kind -ceq 'IntProperty' -and $size -eq 4 -and -not $index) { $result[$label] = [BitConverter]::ToInt32($this.Data, $this.Pos) }
                $this.Pos += $size
            }
            if ($this.Pos -gt $end) { throw 'Property outside export' }
        }
        throw 'No property terminator'
    }
}

$asset = 'PXPar_ImpactEffects.Effects.PX_Impact_Glass_Heli_01'
$capacity = [ordered]@{ MaxParticles = 3500; ParticleReserve = 450 }
$Source = [IO.Path]::GetFullPath($Source); $Output = [IO.Path]::GetFullPath($Output)
if ($Source -eq $Output -or [IO.Path]::GetFileNameWithoutExtension($Output) -cne 'PXPar_ImpactEffects') { throw 'Output must be a separate PXPar_ImpactEffects.upk' }
$p = [MePackage]::new([IO.File]::ReadAllBytes($Source))
$system = $p.Export('weapon_debris')
$props = $p.Ints($system)
if ($props['MaxParticles'] -ne 2300 -or $props['ParticleReserve'] -ne 300) { throw 'Unsupported authored debris capacity' }
# Local references to meshes/modules/system remain positive exports in the renamed package; external materials retain their original package imports.
foreach ($o in $p.Imports) { if ($o.name -ceq [IO.Path]::GetFileNameWithoutExtension($Source)) { throw 'Self-package imports require an explicit remap' } }

$data = [byte[]]$p.Data.Clone()
$p.Pos = $system.offset + 4; $changes = @()
while ($true) {
    $label = $p.FName()
    if ($label -ceq 'None') { break }
    $kind = $p.FName(); $size = $p.U32(); $index = $p.U32()
    if ($kind -ceq 'StructProperty') { [void]$p.FName() }
    if ($kind -ceq 'BoolProperty') { [void]$p.U32(); continue }
    if ($label -ceq 'MaxParticles' -or $label -ceq 'ParticleReserve') {
        if ($kind -cne 'IntProperty' -or $size -ne 4 -or $index) { throw 'Unsupported capacity property layout' }
        $old = [BitConverter]::ToInt32($data, $p.Pos); $target = $capacity[$label]
        [Array]::Copy([BitConverter]::GetBytes([int]$target), 0, $data, $p.Pos, 4)
        $changes += [ordered]@{ property = $label; offset = $p.Pos; before = $old; after = $target }
    }
    $p.Pos += $size
}
if ($changes.Count -ne 2) { throw 'Capacity properties were not found exactly once' }

# Separate package identity; exports and all payload sizes stay unchanged. The GUID is the Python tool's uuid.uuid5(uuid.NAMESPACE_URL, identity).bytes_le,
# identity = source SHA-256 + asset + json.dumps(CAPACITY, sort_keys=True), so both tools write the same package.
$folder = [BitConverter]::ToInt32($data, 12)
$guidPos = 16 + [Math]::Abs($folder) * $(if ($folder -lt 0) { 2 } else { 1 }) + 4 + 24 + 4
function Sha256Hex([byte[]]$bytes) { $h = [Security.Cryptography.SHA256]::Create(); try { ([BitConverter]::ToString($h.ComputeHash($bytes)) -replace '-', '').ToLowerInvariant() } finally { $h.Dispose() } }
$sourceSha = Sha256Hex $p.Data
$keys = [string[]]@($capacity.Keys); [Array]::Sort($keys, [StringComparer]::Ordinal)
$identity = $sourceSha + $asset + '{' + (($keys | ForEach-Object { '"{0}": {1}' -f $_, $capacity[$_] }) -join ', ') + '}'
$namespaceUrl = [byte[]](0x6b, 0xa7, 0xb8, 0x11, 0x9d, 0xad, 0x11, 0xd1, 0x80, 0xb4, 0x00, 0xc0, 0x4f, 0xd4, 0x30, 0xc8)
$sha1 = [Security.Cryptography.SHA1]::Create()
try { $u = $sha1.ComputeHash([byte[]]($namespaceUrl + [Text.Encoding]::UTF8.GetBytes($identity)))[0..15] } finally { $sha1.Dispose() }
$u[6] = ($u[6] -band 0x0F) -bor 0x50; $u[8] = ($u[8] -band 0x3F) -bor 0x80          # RFC 4122 version 5, variant
$guid = [byte[]](@($u[3], $u[2], $u[1], $u[0], $u[5], $u[4], $u[7], $u[6]) + $u[8..15])   # little-endian first three fields
[Array]::Copy($guid, 0, $data, $guidPos, 16)
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Output))
[IO.File]::WriteAllBytes($Output, $data)

$check = [MePackage]::new([IO.File]::ReadAllBytes($Output))
$checked = $check.Ints($check.Export('weapon_debris'))
foreach ($k in $capacity.Keys) { if ($checked[$k] -ne $capacity[$k]) { throw 'Generated package verification failed' } }
# only the GUID and the two values differ from the source: the source with just those bytes taken over must equal the written file
$expected = [byte[]]$p.Data.Clone()
[Array]::Copy($data, $guidPos, $expected, $guidPos, 16)
foreach ($c in $changes) { [Array]::Copy($data, $c.offset, $expected, $c.offset, 4) }
if ($check.Data.Length -ne $p.Data.Length -or -not [Linq.Enumerable]::SequenceEqual($expected, $check.Data)) { throw 'Unexpected package modification' }

$report = [ordered]@{ asset = $asset; source = $Source; source_sha256 = $sourceSha; output = $Output; output_sha256 = (Sha256Hex $check.Data); changes = $changes; package_guid_offset = $guidPos }
$report | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath ([IO.Path]::ChangeExtension($Output, '.json'))
$report
