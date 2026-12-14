#requires -Version 7.3
<#
.SYNOPSIS
快进到 origin/master，更新 Windhawk 便携版中已安装的本仓库模组。
.EXAMPLE
.\Update-Sidebar.ps1
.EXAMPLE
.\Update-Sidebar.ps1 -Mod explorer-multipane -WindhawkPath 'D:\Windhawk-Portable'
#>
[CmdletBinding()]
param(
    [string[]] $Mod,
    [string] $WindhawkPath
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandArgumentPassing = 'Standard'
if (!$IsWindows -or ![Environment]::Is64BitProcess) { throw '请在 Windows 上用 64 位 PowerShell 7.3 或更高版本运行。' }

function Invoke-RepoGit {
    $result = & git -C $PSScriptRoot @args
    if ($LASTEXITCODE) { throw "Git 执行失败，已停止更新。git $args" }
    $result
}

function Get-IniValue([string] $text, [string] $key) {
    if ($text -notmatch "(?im)^$key=([^\r\n]+)") { throw "缺少配置项 $key。" }
    $Matches[1].Trim()
}

if (!$WindhawkPath) {
    $paths = @(Get-Process -Name windhawk -ErrorAction SilentlyContinue |
        Where-Object Path | Select-Object -ExpandProperty Path -Unique)
    if ($paths.Count -ne 1) { throw '请先运行 Windhawk 便携版，或用 -WindhawkPath 指定其目录。' }
    $WindhawkPath = Split-Path -Parent $paths[0]
}
$root = (Get-Item -LiteralPath $WindhawkPath).FullName
$storage = [IO.File]::ReadAllText("$root\windhawk.ini")
if ((Get-IniValue $storage Portable) -ne '1') { throw '仅支持 Windhawk 便携版。' }
$data = [IO.Path]::GetFullPath((Get-IniValue $storage AppDataPath), $root)
$compiler = [IO.Path]::GetFullPath((Get-IniValue $storage CompilerPath), $root)
$engine = [IO.Path]::GetFullPath((Get-IniValue $storage EnginePath), $root)
$mods = "$data\Engine\Mods"

if ((Invoke-RepoGit branch --show-current) -ne 'master') { throw '请在 master 分支执行，脚本不会自动切换分支。' }
Invoke-RepoGit fetch --no-tags origin master
$revision = Invoke-RepoGit rev-parse FETCH_HEAD
Invoke-RepoGit merge --ff-only --no-autostash $revision
if ((Invoke-RepoGit rev-parse HEAD) -ne $revision) { throw '本地存在未推送的提交，已停止安装。' }
Write-Host "origin/master  $($revision.Substring(0, 8))"

$available = @(Invoke-RepoGit ls-tree --name-only $revision |
    Where-Object { $_ -cmatch '^[a-z0-9-]+\.wh\.cpp$' } | ForEach-Object { $_ -replace '\.wh\.cpp$', '' })
if (!$Mod) { $Mod = $available }
foreach ($id in $Mod) {
    if ($id -cnotin $available) { throw "仓库中没有模组 $id。可选项为 $($available -join '、')。" }
}
$sources = @($Mod | ForEach-Object { "$_.wh.cpp" })
if (Invoke-RepoGit diff --name-only HEAD -- @sources) { throw '所选模组有未提交的改动，已停止安装。' }

function Build-SidebarMod([string] $id) {
    $localId = "local@$id"
    $ini = "$mods\$localId.ini"
    $installed = "$data\ModsSource\$localId.wh.cpp"
    if (!(Test-Path -LiteralPath $ini)) {
        Write-Warning "$id 尚未安装，首次安装请使用 Windhawk。"
        return
    }
    # 只改 [Mod] 中的两个字段，保留自定义宿主、启停状态和 [Settings] 原文。
    $config = [IO.File]::ReadAllText($ini)
    $section = ($config -split '(?m)(?<=\n)(?=\[)', 2)[0]
    $oldName = Get-IniValue $section LibraryFileName
    $oldVersion = Get-IniValue $section Version
    if (!$section.StartsWith('[Mod]') -or (Get-IniValue $section Architecture) -ne 'amd64' -or
        $oldName -notmatch "^${localId}_[a-z0-9._+-]+\.dll$") { throw "不支持的模组配置 $ini。" }
    $oldDll = "$mods\64\$oldName"
    if (!(Test-Path -LiteralPath $oldDll -PathType Leaf)) { throw "找不到当前 DLL $oldDll。" }

    $source = "$stage\$localId.wh.cpp"
    [IO.File]::Copy("$PSScriptRoot\$id.wh.cpp", $source)
    $meta = @{}
    foreach ($line in [IO.File]::ReadAllLines($source)) {
        if ($line -eq '// ==/WindhawkMod==') { break }
        if ($line -match '^// @(\w+)\s+(.+)$') { $meta[$Matches[1]] = $Matches[2].Trim() }
    }
    $version = $meta.version
    if ($meta.id -cne $id -or $meta.architecture -ne 'amd64' -or $version -notmatch '^[0-9][a-z0-9.+-]*$') {
        throw "$id 的标识、架构或版本不符合要求。"
    }
    $oldHash = (Get-FileHash -LiteralPath $installed).Hash
    $hash = (Get-FileHash -LiteralPath $source).Hash
    if ($version -eq $oldVersion -and $hash -eq $oldHash) {
        Write-Host "$id $version 已是最新，跳过。"
        return
    }
    $options = @($meta.compilerOptions -split '\s+' | Where-Object { $_ })
    if ($options -notmatch '^-l[\w.+-]+$') { throw "$id 含额外的编译选项，请先核对。" }
    Write-Host "编译 $id  $oldVersion → $version"
    $name = "${localId}_${version}_$tag.dll"
    $flags = @(
        '-std=c++23', '-O2', '-shared', '-static', '-s', '-target', 'x86_64-w64-mingw32',
        '-DUNICODE', '-D_UNICODE', '-DWINVER=0x0A00', '-D_WIN32_WINNT=0x0A00',
        '-D_WIN32_IE=0x0A00', '-DNTDDI_VERSION=0x0A000008', '-D__USE_MINGW_ANSI_STDIO=0',
        '-DWH_MOD', "-DWH_MOD_ID=L`"$localId`"", "-DWH_MOD_VERSION=L`"$version`"",
        "$engine\64\windhawk.lib", '-include', 'windhawk_api.h', $source,
        '-Wl,--export-all-symbols', '-o', "$stage\$name"
    )
    & "$compiler\bin\clang++.exe" @flags @options | Out-Host
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath "$stage\$name")) { throw "$id 编译失败，未切换任何模组。" }
    $updated = $section -replace '(?im)^LibraryFileName=[^\r\n]+', "LibraryFileName=$name" `
                        -replace '(?im)^Version=[^\r\n]+', "Version=$version"
    $updated += $config.Substring($section.Length)
    [IO.File]::WriteAllText("$stage\$localId.ini", $updated, [Text.Encoding]::Unicode)
    [pscustomobject]@{
        Id = $id; Source = $source; Installed = $installed; OldHash = $oldHash; Hash = $hash
        Ini = $ini; Config = $config; Updated = $updated; NewIni = "$stage\$localId.ini"
        Name = $name; OldDll = $oldDll; ProcessName = [IO.Path]::GetFileNameWithoutExtension($meta.include)
    }
}

function Install-SidebarMod($item) {
    $id = $item.Id
    $dll = "$mods\64\$($item.Name)"
    $active = @(Get-Process -Name $item.ProcessName -ErrorAction SilentlyContinue |
        Where-Object { $_.Modules.FileName -contains $item.OldDll })
    if ([IO.File]::ReadAllText($item.Ini) -cne $item.Config -or
        (Get-FileHash -LiteralPath $item.Installed).Hash -ne $item.OldHash) {
        throw "$id 在编译期间发生更改，已停止安装。"
    }
    $backup = "$backupRoot\$id"
    [void][IO.Directory]::CreateDirectory($backup)
    foreach ($file in $item.Ini, $item.Installed, $item.OldDll) {
        Copy-Item -LiteralPath $file -Destination $backup
    }
    Write-Host "已备份到 $backup"
    # 旧 DLL 可能仍在使用。最后一次性替换 INI，让 Windhawk 读取完整的新配置。
    [IO.File]::Move("$stage\$($item.Name)", $dll)
    try {
        [IO.File]::Move($item.Source, $item.Installed, $true)
        [IO.File]::Move($item.NewIni, $item.Ini, $true)
        if ([IO.File]::ReadAllText($item.Ini) -cne $item.Updated -or
            (Get-FileHash -LiteralPath $item.Installed).Hash -ne $item.Hash) { throw "$id 安装回读失败。" }
        $deadline = [DateTime]::UtcNow.AddSeconds(15)
        foreach ($process in $active) {
            while (!$process.HasExited) {
                $process.Refresh()
                if ($process.Modules.FileName -contains $dll) { break }
                if ([DateTime]::UtcNow -ge $deadline) { throw "$id 等待宿主加载超时。" }
                Start-Sleep -Milliseconds 250
            }
            if (!$process.HasExited) { Write-Host "$($process.ProcessName) 已加载 $($item.Name)" }
        }
        if (!$active) { Write-Host "$id 已更新。未检测到加载旧版的进程，保留原启停状态。" }
    } catch {
        if ([IO.File]::ReadAllText($item.Ini) -ceq $item.Updated) {
            [IO.File]::Copy("$backup\local@$id.ini", $item.NewIni)
            [IO.File]::Move($item.NewIni, $item.Ini, $true)
        }
        if ([IO.File]::ReadAllText($item.Ini) -ceq $item.Config) {
            if (!(Test-Path -LiteralPath $item.Source)) {
                [IO.File]::Copy("$backup\local@$id.wh.cpp", $item.Installed, $true)
            }
            Write-Warning "$id 未完成安装，保留原配置和源码。"
            Remove-Item -LiteralPath $dll -ErrorAction SilentlyContinue
        }
        throw
    }
}

$tag = [guid]::NewGuid().ToString('N').Substring(0, 8).ToUpperInvariant()
$backupRoot = "$data\Backups\sidebar-$(Get-Date -Format 'yyyyMMdd-HHmmss')-$tag"
$stage = Join-Path $data ".sidebar-$tag"
[void](New-Item -ItemType Directory -Path $stage)
try {
    $pending = @(foreach ($id in ($Mod | Select-Object -Unique)) { Build-SidebarMod $id })
    foreach ($item in $pending) { Install-SidebarMod $item }
    Write-Host "检查完成，共更新 $($pending.Count) 个模组。"
} finally {
    Get-ChildItem -LiteralPath $stage -File | Remove-Item -Force
    [IO.Directory]::Delete($stage)
}
