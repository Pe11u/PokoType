param(
    [string]$Version = "1.0.0",
    [string]$Manufacturer = "PokoType"
)

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$dist = Join-Path $root "dist"
New-Item -ItemType Directory -Force $dist | Out-Null

Push-Location $root
try {
    dotnet tool restore | Out-Null

    $targets = @(
        @{ Arch = "x64"; Platform = "x64";   Dir = "build"   },
        @{ Arch = "x86"; Platform = "Win32"; Dir = "build32" }
    )

    foreach ($t in $targets) {
        $log = cmake -S . -B $t.Dir -G "Visual Studio 17 2022" -A $t.Platform 2>&1
        if ($LASTEXITCODE -ne 0) { $log | Write-Host; throw "CMake configure failed for $($t.Arch)" }
        $log = cmake --build $t.Dir --config Release --target poko 2>&1
        if ($LASTEXITCODE -ne 0) { $log | Write-Host; throw "Build failed for $($t.Arch)" }

        $exe = Join-Path $root "$($t.Dir)\Release\poko.exe"
        $msi = Join-Path $dist "PokoType-$Version-$($t.Arch).msi"
        dotnet wix build installer\PokoType.wxs -arch $t.Arch `
            -d "Version=$Version" -d "Manufacturer=$Manufacturer" -d "ExePath=$exe" -d "Root=$root" `
            -o $msi
        if ($LASTEXITCODE -ne 0) { throw "MSI build failed for $($t.Arch)" }
        Remove-Item ([IO.Path]::ChangeExtension($msi, ".wixpdb")) -ErrorAction SilentlyContinue
        Write-Host "built $msi"
    }
}
finally {
    Pop-Location
}
