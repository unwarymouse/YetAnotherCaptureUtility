# Configures, builds and tests the app. Needs the OBS build and dist\ (Task 2).
. "$PSScriptRoot\env.ps1"
$build = Join-Path $Root 'build\app'
& $CMake -S $Root -B $build -G $Generator -A x64 "-DCMAKE_GENERATOR_INSTANCE=$VsInstance"
if ($LASTEXITCODE) { throw 'Configure failed.' }
& $CMake --build $build --config $Config --parallel
if ($LASTEXITCODE) { throw 'Build failed.' }
& $CTest --test-dir $build -C $Config --output-on-failure
if ($LASTEXITCODE) { throw 'Tests failed.' }
Write-Host 'Build and tests complete.'
