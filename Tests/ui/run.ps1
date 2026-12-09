# Windows twin of run.sh: runs the click-through scripts against the built app, one fresh start per script, with its
# own throwaway settings and its own folder for everything it writes. See Source/AppScript.h for the steps.
#
#   powershell -ExecutionPolicy Bypass -File Tests\ui\run.ps1                       all scripts in Tests\ui
#   powershell -ExecutionPolicy Bypass -File Tests\ui\run.ps1 Tests\ui\pads.txt     just these
#
# HEDRON_APP, HEDRON_UI_OUT, HEDRON_UI_PREFIX, HEDRON_UI_RPP: as in run.sh. The run plays on the computer's real audio
# interface, very quietly (HEDRON_APP_TESTGAIN, default 0.05). Exit code: 0 when every script passed, 1 if not, 2 when
# another run is going.
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Scripts)

$here = $PSScriptRoot
$app = if ($env:HEDRON_APP) { $env:HEDRON_APP } else { Join-Path $here '..\..\build\Hedron_artefacts\Release\Standalone\Hedron.exe' }
$out = if ($env:HEDRON_UI_OUT) { $env:HEDRON_UI_OUT } else { Join-Path $env:TEMP 'hedron-ui' }
$prefix = if ($env:HEDRON_UI_PREFIX) { $env:HEDRON_UI_PREFIX } else { 'ui' }
$settings = Join-Path $env:APPDATA 'Hedron'
if (-not $env:HEDRON_APP_TESTGAIN) { $env:HEDRON_APP_TESTGAIN = '0.05' }

$lock = Join-Path $env:TEMP 'hedron-ui.lock'
if (Test-Path $lock) {
    $other = (Get-Content $lock -ErrorAction SilentlyContinue | Select-Object -First 1)
    if ($other -match '^\d+$' -and (Get-Process -Id ([int]$other) -ErrorAction SilentlyContinue)) {
        Write-Output "Another run of the click-through scripts is going (PID $other, lock $lock): one at a time."
        exit 2
    }
}
Set-Content -Path $lock -Value $PID

try {
    if (-not $Scripts -or $Scripts.Count -eq 0) {
        $Scripts = Get-ChildItem (Join-Path $here '*.txt') | Where-Object { $_.Name -notmatch '\.2\.txt$' } | ForEach-Object { $_.FullName }
    }
    $failed = 0
    foreach ($script in $Scripts) {
        if (-not (Test-Path $script)) { Write-Output "FAIL  ${script}: no such script"; $failed = 1; continue }
        $script = (Resolve-Path $script).Path
        $name = [IO.Path]::GetFileNameWithoutExtension($script)
        $dir = Join-Path $out $name
        if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
        New-Item -ItemType Directory -Force $dir | Out-Null
        Remove-Item -Force (Join-Path $settings "$prefix-$name.settings") -ErrorAction SilentlyContinue
        Remove-Item -Force (Join-Path $settings "$prefix-$name ui.settings") -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force (Join-Path $settings "$prefix-$name files") -ErrorAction SilentlyContinue
        $import = ''
        if (Select-String -Path $script -Pattern '^# needs: rpp' -Quiet) {
            if (-not $env:HEDRON_UI_RPP -or -not (Test-Path $env:HEDRON_UI_RPP)) { Write-Output "SKIP  $name (set HEDRON_UI_RPP to a REAPER project)"; continue }
            New-Item -ItemType Directory -Force (Join-Path $dir 'project') | Out-Null
            Copy-Item $env:HEDRON_UI_RPP (Join-Path $dir 'project\Set.RPP')
            # a junction to the Media folder (no admin needed, unlike a symbolic link)
            New-Item -ItemType Junction -Path (Join-Path $dir 'project\Media') -Target (Join-Path (Split-Path $env:HEDRON_UI_RPP) 'Media') | Out-Null
            $import = Join-Path $dir 'project\Set.RPP'
        }
        $log = Join-Path $dir 'log.txt'
        $run = {
            param($s, $l)
            $env:HEDRON_APP_SETTINGS = "$prefix-$name"; $env:HEDRON_APP_SCRIPT = $s; $env:HEDRON_APP_SCRIPT_LOG = $l
            $env:HEDRON_APP_SCRIPT_TMP = $dir; $env:HEDRON_GENERATED_DIR = Join-Path $dir 'generated'; $env:HEDRON_APP_IMPORT = $import
            $p = Start-Process -FilePath $app -PassThru -RedirectStandardOutput (Join-Path $dir 'stdout.txt') -RedirectStandardError (Join-Path $dir 'stderr.txt')
            $null = $p.Handle   # (held, or ExitCode is empty once it's gone)
            $p.WaitForExit()
            $p.ExitCode
        }
        $code = & $run $script $log
        # <name>.2.txt: a second start with the same settings (what the app does when it's opened again)
        $second = $script -replace '\.txt$', '.2.txt'
        if ($code -eq 0 -and (Test-Path $second)) {
            Move-Item $log (Join-Path $dir 'log-first-start.txt')
            $import = ''
            $code = & $run $second $log
        }
        if ($code -eq 0 -and (Select-String -Path $log -Pattern '^ALL PASSED' -Quiet -ErrorAction SilentlyContinue)) { Write-Output "PASS  $name" }
        else {
            Write-Output "FAIL  $name (exit $code): $log"
            if (Test-Path $log) { Select-String -Path $log -Pattern '^FAIL' -Context 0, 1 | ForEach-Object { $_.Line; $_.Context.PostContext } }
            $failed = 1
        }
        Remove-Item -Force (Join-Path $settings "$prefix-$name.settings") -ErrorAction SilentlyContinue
        Remove-Item -Force (Join-Path $settings "$prefix-$name ui.settings") -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force (Join-Path $settings "$prefix-$name files") -ErrorAction SilentlyContinue
    }
    exit $failed
}
finally { Remove-Item -Force $lock -ErrorAction SilentlyContinue }
