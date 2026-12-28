#Requires -Version 7.4
param(
    [string]$Window = "../window/target/package",
    [string]$Archive = "target/wgpu-windows-x86_64-gnu-release.zip",
    [switch]$Tests
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
if (!(Get-Command gcc -ErrorAction SilentlyContinue)) {
    $env:Path = "C:\msys64\ucrt64\bin;$env:Path"
}
if ((gcc -dumpmachine) -ne "x86_64-w64-mingw32") {
    throw "Expected x64 MinGW gcc"
}
$wgpu = "target/wgpu-v29.0.1.1/windows-x86_64"
$package = "target/package"
New-Item -ItemType Directory -Force $wgpu,$package | Out-Null
if (!(Test-Path $Archive)) {
    gh release download v29.0.1.1 -R gfx-rs/wgpu-native -p wgpu-windows-x86_64-gnu-release.zip -O $Archive
}
if ((Get-FileHash $Archive).Hash -ne "d471e3614733c1d4ddd61bfd19868356477d0d37bf531bf8c6cb64a7f579bd2a") {
    throw "Unexpected wgpu-native archive hash"
}
tar -xf $Archive -C $wgpu
$flags = "-std=c23", "-Inative", "-I$wgpu/include", "-I$Window"
gcc @flags -O2 -c native/gpu.c -o target/gpu.o
gcc @flags -O2 -c native/paint.c -o target/paint.o
Copy-Item "$wgpu/lib/libwgpu_native.a" "$package/libhilen_gpu.a" -Force
ar rcs "$package/libhilen_gpu.a" target/gpu.o target/paint.o
Copy-Item native/hilen_gpu.h,native/LICENSE.txt $package
if ($Tests) {
    if (!(Test-Path "$Window/libhilen_window.a")) {
        throw "Tests require the MinGW window archive in $Window/libhilen_window.a"
    }
    Copy-Item "$Window/SDL3.dll" target
    foreach ($test in "pixels", "surface") {
        gcc @flags "tests/$test.c" "$package/libhilen_gpu.a" "$Window/libhilen_window.a" "$Window/SDL3.lib" -static -lws2_32 -luserenv -lbcrypt -lntdll -lopengl32 -lgdi32 -o "target/test-$test.exe"
    }
}
