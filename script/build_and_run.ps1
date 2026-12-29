# Run from a Visual Studio x64 developer shell with a bootstrapped vcpkg.
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$build = Join-Path $project 'build-win'
$vcpkg = $env:VCPKG_ROOT
if (!$vcpkg) { $vcpkg = $env:VCPKG_INSTALLATION_ROOT }
if (!$vcpkg) { throw 'Set VCPKG_ROOT to a bootstrapped vcpkg checkout. See knowledge/operations/desktop.md.' }
$verify = $args[0] -eq '--verify'
$testOptions = @()
if ($verify) { $testOptions += '-DBUILD_TESTING=ON' }
cmake -S "$project" -B "$build" -A x64 -DAGENT_WORLD_BUILD_WINDOW=ON `
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkg/scripts/buildsystems/vcpkg.cmake" `
    -DVCPKG_TARGET_TRIPLET=x64-windows-static @testOptions
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build "$build" --config Release --parallel 4
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($verify) {
    ctest --test-dir "$build" -C Release --output-on-failure --no-tests=error
} else {
    & "$build/Release/agent-world-window.exe" @args
}
exit $LASTEXITCODE
