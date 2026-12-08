# 低内存机器用 2 个并行任务构建，避免 ninja 并行编译耗尽内存。
# 先在终端激活 ESP-IDF 环境（idf.py 与 ninja 在 PATH 中），再运行：
#   powershell -ExecutionPolicy Bypass -File .\build_lowmem.ps1
param([int]$Jobs = 2)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
$code = 0
try {
    if (-not (Test-Path 'build\build.ninja')) {
        idf.py reconfigure
        $code = $LASTEXITCODE
    }
    if ($code -eq 0) {
        ninja -C build -j $Jobs
        $code = $LASTEXITCODE
    }
} finally {
    Pop-Location
}
exit $code