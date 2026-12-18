# Use the same offscreen software driver for the shader and settings probes
$ErrorActionPreference = 'Stop'
$archive = "$env:RUNNER_TEMP\lavapipe.zip"
$driver = "$env:RUNNER_TEMP\lavapipe"
Invoke-WebRequest 'https://github.com/jakoch/rasterizers/releases/download/20261006/lavapipe-x64-26.2.4.zip' -OutFile $archive
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne 'dd6d69c0df698bacf6633711912e8eb1cf6e70b2796d46240c7ee3708e27a438') {
    throw 'Lavapipe archive checksum mismatch'
}
Expand-Archive -LiteralPath $archive -DestinationPath $driver
Copy-Item -LiteralPath build/vulkan/bin/vulkan-1.dll -Destination build/windows/

# Elevated Windows runners cannot rely on VK_DRIVER_FILES
$manifest = "$driver\lvp.json"
@{
    file_format_version = '1.0.0'
    ICD = @{
        library_path = (Resolve-Path "$driver\bin\vulkan_lvp.dll").Path
        api_version = '1.3.0'
    }
} | ConvertTo-Json | Set-Content -LiteralPath $manifest -Encoding utf8NoBOM

$drivers = [Microsoft.Win32.Registry]::LocalMachine.CreateSubKey('SOFTWARE\Khronos\Vulkan\Drivers')
try {
    $drivers.SetValue($manifest, 0, [Microsoft.Win32.RegistryValueKind]::DWord)
    ctest --test-dir build/windows --no-tests=error --output-on-failure --parallel 4 --output-junit Testing/Temporary/results.xml
    if ($LASTEXITCODE) { throw "CTest failed with exit code $LASTEXITCODE" }
    python -B tests/check_probes.py build/windows/Testing/Temporary/results.xml game-shader-gpu game-settings-gpu game-windows-memory
    if ($LASTEXITCODE) { throw "A required Windows runtime probe did not pass" }
} finally {
    $drivers.DeleteValue($manifest, $false)
    $drivers.Dispose()
}
