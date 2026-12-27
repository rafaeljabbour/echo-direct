# Connects the coding agents on this computer to an Echo: fetches the desk and runs its "connect".  The Echo's page gives the line:
#
#   powershell -NoProfile -c "& ([scriptblock]::Create((irm <source>/desk/connect.ps1))) <source> <the Echo's address> <code>"
#
# <source> is the Echo's own version on GitHub, by its commit, so the desk is the one that belongs to it.  Where there is no
# Python 3.8 or later, uv brings one, into .echo-desk in your folder alone: its release from GitHub, checked against the checksum here.
param([string]$src, [string]$at, [string]$code)
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
$dir = Join-Path $env:USERPROFILE '.echo-desk'
New-Item -ItemType Directory -Force $dir | Out-Null
Invoke-WebRequest "$src/desk/desk.py" -OutFile "$dir\desk.py.new" -UseBasicParsing
Move-Item -Force "$dir\desk.py.new" "$dir\desk.py"

function Find-Python {
    $ErrorActionPreference = 'Continue'         # (what Windows offers as "python" without one installed only prints where to get it)
    foreach ($p in 'python', 'python3', 'py') {
        $c = Get-Command $p -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $c) { continue }
        $found = (& $c.Source -c "import sys; print(sys.executable if sys.version_info >= (3, 8) else '')" 2>&1 | Out-String).Trim()
        if ($LASTEXITCODE -eq 0 -and $found -and (Test-Path -LiteralPath $found)) { return $found }
    }
}
$py = Find-Python
if (-not $py) {
    $uv = '0.14.0'; $arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'aarch64' } else { 'x86_64' }
    $sum = @{ x86_64 = '4599e5fcab7f4eb1c1524c2ead0a95f825971b5d32015cdc22477193b4b7e27f'; aarch64 = '8499027486706f43a068b484e8ff22cc2eafe84d9207da46de848832544ff404' }[$arch]
    $from = if ($env:DESK_UV) { $env:DESK_UV } else { 'https://github.com/astral-sh/uv/releases/download' }
    Write-Host "desk: no Python here, so I fetch one into $dir (with uv $uv, from GitHub)"
    Invoke-WebRequest "$from/$uv/uv-$arch-pc-windows-msvc.zip" -OutFile "$dir\uv.zip" -UseBasicParsing
    if ((Get-FileHash "$dir\uv.zip" -Algorithm SHA256).Hash -ne $sum) { Remove-Item "$dir\uv.zip"; throw "desk: what came is not uv $uv (its checksum differs). Nothing was run." }
    Expand-Archive "$dir\uv.zip" "$dir\uv" -Force; Remove-Item "$dir\uv.zip"
    $env:UV_PYTHON_INSTALL_DIR = "$dir\python"         # (and nothing of it anywhere else: no cache, no command on the PATH, no entry in the registry)
    & "$dir\uv\uv.exe" python install -q --no-cache --no-bin --no-registry 3.13
    $py = (& "$dir\uv\uv.exe" python find --managed-python --no-project 3.13 | Out-String).Trim()
}
$env:DESK_SOURCE = $src; $env:DESK_CODE = $code          # (not as an argument, which others on this computer might read while its question stands)
& $py "$dir\desk.py" connect $at
exit $LASTEXITCODE
