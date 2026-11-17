# 저장소의 실습 소스를 Raspberry Pi로 복사한다.
# 사용: .\scripts\sync-to-pi.ps1
#       .\scripts\sync-to-pi.ps1 -PiHost msk@192.168.0.101

param(
    # SSH 접속 대상(사용자@주소)
    [string]$PiHost = "msk@192.168.0.100",
    # Pi 쪽 복사 위치. 상대 경로는 Pi 사용자의 홈 기준이다.
    [string]$PiDir = "Projects/EnviroBot",
    # 저장소 루트 기준으로 복사할 항목. 구조를 그대로 유지한다.
    [string[]]$Paths = @("kernel")
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$Archive = Join-Path $env:TEMP "envirobot-sync.tar"
$RemoteArchive = "/tmp/envirobot-sync.tar"

# PowerShell 파이프는 바이너리를 깨뜨릴 수 있어 tar를 파일로 만든 뒤 보낸다.
tar -cf $Archive -C $RepoRoot @Paths
if ($LASTEXITCODE -ne 0) { throw "tar 묶기 실패" }

try {
    scp -q $Archive "${PiHost}:$RemoteArchive"
    if ($LASTEXITCODE -ne 0) { throw "scp 전송 실패" }

    # 덮어쓰기만 한다. 저장소에서 지운 파일은 Pi에 남는다.
    ssh $PiHost "mkdir -p '$PiDir' && tar -xmf $RemoteArchive -C '$PiDir' && rm -f $RemoteArchive"
    if ($LASTEXITCODE -ne 0) { throw "Pi에서 풀기 실패" }
}
finally {
    Remove-Item $Archive -ErrorAction SilentlyContinue
}

Write-Host "복사 완료: $($Paths -join ', ') -> ${PiHost}:$PiDir"
