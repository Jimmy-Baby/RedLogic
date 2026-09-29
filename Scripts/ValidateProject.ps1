[CmdletBinding()]
param
(
    [ValidateSet("Debug", "Release", "All")]
    [string] $Configuration = "Debug",

    [switch] $SkipGeneration,

    [switch] $Rebuild
)

$repositoryRoot = Split-Path -Parent $PSScriptRoot
$premakePath = Join-Path $repositoryRoot "vendor\bin\premake\Windows\premake5.exe"
$solutionPath = Join-Path $repositoryRoot "RedLogic.sln"

function Write-Phase([string] $name)
{
    Write-Host "`n== $name =="
}

function Format-CommandArgument([string] $argument)
{
    if ($argument -match '[\s";&|<>()@#]')
    {
        return '"' + $argument.Replace('"', '\"') + '"'
    }

    return $argument
}

function Invoke-NativeCommand([string] $executable, [string[]] $arguments)
{
    $displayArguments = $arguments | ForEach-Object { Format-CommandArgument $_ }
    $displayCommand = '"' + $executable + '"'

    if ($displayArguments.Count -gt 0)
    {
        $displayCommand += " " + ($displayArguments -join " ")
    }

    Write-Host "> $displayCommand"
    & $executable @arguments
    $exitCode = $LASTEXITCODE

    if ($exitCode -ne 0)
    {
        Write-Error "Command failed with exit code $exitCode."
        exit $exitCode
    }
}

function Find-MSBuild()
{
    $vsWhereCommand = Get-Command "vswhere.exe" -CommandType Application -ErrorAction SilentlyContinue
    $vsWherePath = $null

    if ($null -ne $vsWhereCommand)
    {
        $vsWherePath = $vsWhereCommand.Source
    }
    else
    {
        $visualStudioInstallerPath = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"

        if (Test-Path -LiteralPath $visualStudioInstallerPath -PathType Leaf)
        {
            $vsWherePath = $visualStudioInstallerPath
        }
    }

    if ($null -ne $vsWherePath)
    {
        $msBuildPaths = & $vsWherePath -latest -version "[17.0,18.0)" -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe"
        $exitCode = $LASTEXITCODE

        if ($exitCode -ne 0)
        {
            Write-Error "vswhere failed with exit code $exitCode."
            exit $exitCode
        }

        $msBuildPath = $msBuildPaths | Select-Object -First 1

        if ([string]::IsNullOrWhiteSpace($msBuildPath))
        {
            Write-Error "vswhere did not find Visual Studio 2022 MSBuild."
            exit 1
        }

        return $msBuildPath
    }

    $msBuildCommand = Get-Command "MSBuild.exe" -CommandType Application -ErrorAction SilentlyContinue

    if ($null -eq $msBuildCommand)
    {
        Write-Error "MSBuild.exe was not found. Install Visual Studio 2022 with Desktop development with C++."
        exit 1
    }

    return $msBuildCommand.Source
}

if (!(Test-Path -LiteralPath $premakePath -PathType Leaf))
{
    Write-Error "Pinned Premake executable not found: $premakePath"
    exit 1
}

$msBuildPath = Find-MSBuild
$configurations = @($Configuration)

if ($Configuration -eq "All")
{
    $configurations = @("Debug", "Release")
}

Push-Location $repositoryRoot

try
{
    if (!$SkipGeneration)
    {
        Write-Phase "Generate Visual Studio 2022 solution"
        Invoke-NativeCommand $premakePath @("--file=Build-Project.lua", "vs2022")

        if (!(Test-Path -LiteralPath $solutionPath -PathType Leaf))
        {
            Write-Error "Premake did not generate the expected solution: $solutionPath"
            exit 1
        }
    }

    foreach ($requestedConfiguration in $configurations)
    {
        Write-Phase "Build $requestedConfiguration|x64"
        $buildTarget = "/t:Core\RedLogicCore;Applications\RedLogic;Tests\RedLogicTests"

        if ($Rebuild)
        {
            $buildTarget = "/t:Rebuild"
        }

        Invoke-NativeCommand $msBuildPath @(
            $solutionPath,
            "/m",
            $buildTarget,
            "/p:Configuration=$requestedConfiguration",
            "/p:Platform=x64"
        )

        $testPath = Join-Path $repositoryRoot "bin\$requestedConfiguration-windows-x86_64\RedLogicTests\RedLogicTests.exe"

        if (!(Test-Path -LiteralPath $testPath -PathType Leaf))
        {
            Write-Error "Test executable not found after a successful build: $testPath"
            exit 1
        }

        Write-Phase "Test $requestedConfiguration|x64"
        Invoke-NativeCommand $testPath @()
    }
}
finally
{
    Pop-Location
}

Write-Host "`nValidation succeeded."
