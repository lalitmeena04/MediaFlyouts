param([Parameter(Mandatory)][string]$RepositoryRoot)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

function Assert-Equal($Actual, $Expected, [string]$Message) {
    if ($Actual -cne $Expected) { throw "$Message Expected '$Expected', got '$Actual'." }
}

function Assert-Fails([scriptblock]$Action, [string]$Message) {
    try { & $Action } catch {
        if ($_.Exception.Message -notlike "*$Message*") { throw }
        return
    }
    throw "Expected failure containing '$Message'."
}

$scriptPath = Join-Path $RepositoryRoot 'mediaflyouts.ps1'
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($scriptPath, [ref]$tokens, [ref]$errors)
if ($errors.Count -gt 0) { throw ($errors | Out-String) }

# Load functions without running the script's command dispatcher.
$required = @('Write-Ok', 'Write-Warn', 'Write-Err', 'Write-Info', 'Get-BinDir',
              'Get-AppExe', 'Stop-RunningApp', 'Invoke-Run')
$definitions = $ast.FindAll({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst]
}, $false)
foreach ($name in $required) {
    $definition = @($definitions | Where-Object { $_.Name -eq $name })
    Assert-Equal $definition.Count 1 "Missing function $name."
    Invoke-Expression $definition[0].Extent.Text
}

$RepoRoot = $RepositoryRoot
$AppName = 'MediaFlyouts'
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('MediaFlyouts-run-test-' + [Guid]::NewGuid().ToString('N'))
$exePath = Join-Path $scratch 'MediaFlyouts.exe'
$variables = @('MEDIAFLYOUTS_ENTITLEMENT', 'MEDIAFLYOUTS_DEV_INSTALL_SOURCE', 'MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION')
$original = @{}
foreach ($name in $variables) { $original[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }

try {
    New-Item -ItemType Directory -Path $scratch | Out-Null
    New-Item -ItemType File -Path $exePath | Out-Null

    $script:stoppedIds = @()
    function Get-Process {
        param($Name, $ErrorAction)
        [pscustomobject]@{ Id = 101; Path = $exePath }
        [pscustomobject]@{ Id = 102; Path = (Join-Path $scratch 'other\MediaFlyouts.exe') }
    }
    function Stop-Process {
        param([int]$Id, [switch]$Force, $ErrorAction)
        $script:stoppedIds += $Id
    }
    Stop-RunningApp -ExePath $exePath
    Assert-Equal $script:stoppedIds.Count 1 'Only the selected executable may be stopped.'
    Assert-Equal $script:stoppedIds[0] 101 'The selected process must be stopped by PID.'

    $script:stoppedTargets = @()
    function Stop-RunningApp {
        param([string]$ExePath)
        $script:stoppedTargets += $ExePath
    }
    $script:launches = @()
    $script:failLaunch = $false
    function Start-Process {
        param([string]$FilePath, [string]$WorkingDirectory)
        $script:launches += [pscustomobject]@{
            Path = $FilePath
            Directory = $WorkingDirectory
            Entitlement = [Environment]::GetEnvironmentVariable('MEDIAFLYOUTS_ENTITLEMENT', 'Process')
            Source = [Environment]::GetEnvironmentVariable('MEDIAFLYOUTS_DEV_INSTALL_SOURCE', 'Process')
            StoreVersion = [Environment]::GetEnvironmentVariable('MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION', 'Process')
        }
        if ($script:failLaunch) { throw 'Simulated launch failure' }
    }

    $AppDir = $scratch
    $Config = 'debug'
    $InstallSource = 'store'
    $StoreUpdateVersion = 'none'
    $env:MEDIAFLYOUTS_ENTITLEMENT = 'pro'
    $env:MEDIAFLYOUTS_DEV_INSTALL_SOURCE = 'installer'
    $env:MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION = '2.3.0'
    foreach ($Entitlement in @('free', 'trial', 'pro')) {
        Invoke-Run
        $launch = $script:launches[-1]
        Assert-Equal $launch.Entitlement $Entitlement 'Launch entitlement.'
        Assert-Equal $launch.Source 'store' 'Launch install source.'
        Assert-Equal $launch.StoreVersion 'none' 'Existing Store simulation must still work.'
        Assert-Equal $launch.Path $exePath 'Launch target.'
        Assert-Equal $launch.Directory $scratch 'Launch working directory.'
        Assert-Equal $script:stoppedTargets[-1] $exePath 'Run must stop only its target executable.'
        Assert-Equal $env:MEDIAFLYOUTS_ENTITLEMENT 'pro' 'Restore caller entitlement.'
        Assert-Equal $env:MEDIAFLYOUTS_DEV_INSTALL_SOURCE 'installer' 'Restore caller install source.'
        Assert-Equal $env:MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION '2.3.0' 'Restore caller Store response.'
    }

    $Entitlement = 'auto'
    $InstallSource = 'auto'
    $StoreUpdateVersion = ''
    Invoke-Run
    Assert-Equal $script:launches[-1].Entitlement $null 'Normal runs must not inherit a simulated tier.'
    Assert-Equal $script:launches[-1].Source $null 'Normal runs must detect the install source.'
    Assert-Equal $script:launches[-1].StoreVersion $null 'Normal runs must use real Store offers.'
    Assert-Equal $env:MEDIAFLYOUTS_ENTITLEMENT 'pro' 'Auto must restore the caller environment too.'

    $Entitlement = 'free'
    $InstallSource = 'store'
    $script:failLaunch = $true
    Assert-Fails { Invoke-Run } 'Simulated launch failure'
    Assert-Equal $env:MEDIAFLYOUTS_ENTITLEMENT 'pro' 'Restore entitlement when launch fails.'
    Assert-Equal $env:MEDIAFLYOUTS_DEV_INSTALL_SOURCE 'installer' 'Restore source when launch fails.'
    Assert-Equal $env:MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION '2.3.0' 'Restore Store offer when launch fails.'
    $script:failLaunch = $false
    $stopsBeforeValidation = $script:stoppedTargets.Count
    $InstallSource = 'portable'
    Assert-Fails { Invoke-Run } 'requires -InstallSource store'
    $InstallSource = 'store'
    $Config = 'release'
    Assert-Fails { Invoke-Run } 'requires a debug build'
    Assert-Equal $script:stoppedTargets.Count $stopsBeforeValidation 'Reject invalid options before stopping any app.'

    foreach ($name in $variables) {
        Remove-Item -LiteralPath "Env:\$name" -ErrorAction SilentlyContinue
        Assert-Equal ([Environment]::GetEnvironmentVariable($name, 'Process')) $null "Unset $name before launch."
    }
    $Config = 'debug'
    Invoke-Run
    foreach ($name in $variables) {
        Assert-Equal ([Environment]::GetEnvironmentVariable($name, 'Process')) $null "Remove temporary $name."
    }
    Write-Host 'RunScriptTest: all checks passed.'
} finally {
    foreach ($name in $variables) {
        if ($null -eq $original[$name]) {
            Remove-Item -LiteralPath "Env:\$name" -ErrorAction SilentlyContinue
        } else {
            [Environment]::SetEnvironmentVariable($name, $original[$name], 'Process')
        }
    }
    if (Test-Path -LiteralPath $exePath) { Remove-Item -LiteralPath $exePath -Force }
    if (Test-Path -LiteralPath $scratch) { Remove-Item -LiteralPath $scratch -Force }
}
