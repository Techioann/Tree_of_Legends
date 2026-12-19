<#
  Tree of Legends: pakuje gre (Shipping), sprawdza paczke i wysyla ja na Steam (SteamPipe).
    SpakujIWyslij.bat                          pakuje, pokazuje podsumowanie, pyta i wysyla
    PackAndUpload.ps1 -NoUpload                tylko pakuje i sprawdza
    PackAndUpload.ps1 -SkipPack                wysyla ostatnia sprawdzona paczke
    PackAndUpload.ps1 -Branch beta             po wyslaniu ustawia build na podanej galezi (nie "default")
  Haslo i Steam Guard wpisujesz sam w oknie steamcmd; skrypt ich nie widzi i nie zapisuje (pamieta tylko login, w Saved/).
#>
param([switch]$NoUpload, [switch]$SkipPack, [string]$Description = '', [string]$Branch = '',
      [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8', [string]$ContentBuilder = "$env:USERPROFILE\Desktop\sdk\tools\ContentBuilder")
$ErrorActionPreference = 'Stop'
$AppId = '4577510'; $DepotId = '4577511'
$Root = (Resolve-Path "$PSScriptRoot\..\..").Path; $Work = "$Root\Saved\SteamBuild"; $Stage = "$Work\stage"; $Win = "$Stage\Windows"; $Stamp = "$Work\checked.json"
$PackLog = "$Work\pack.log"; $Out = "$Work\output"
function Stop-Here([string]$m) { Write-Host "`nSTOP: $m" -ForegroundColor Red; exit 1 }
function Step([string]$m) { Write-Host "`n== $m" -ForegroundColor Cyan }
New-Item -ItemType Directory -Force $Work, $Out | Out-Null

# The map the menu opens must be in the package (19.12: it was missing and the game said "Connection lost").
$src = Get-Content "$Root\Source\Tree_of_Legends\TOLSessionSubsystem.cpp" -Raw
if ($src -notmatch 'DefaultGameMap = TEXT\("/Game/Maps/([^"]+)"\)') { Stop-Here 'Nie znam mapy gry (DefaultGameMap w TOLSessionSubsystem.cpp).' }
$Maps = @('Menu', $Matches[1])
$Version = if ((Get-Content "$Root\Config\DefaultGame.ini" -Raw) -match '(?m)^ProjectVersion=(\S+)') { $Matches[1] } else { '?' }
$Commit = (& git -C $Root rev-parse --short HEAD); $Dirty = [bool](& git -C $Root status --porcelain -uno)

if (-not $SkipPack) {
    Step 'Pakowanie (Shipping)'
    Write-Host 'Niezapisane zmiany w edytorze nie wejda do paczki. Zapisz je najpierw (Ctrl+Shift+S).'
    Remove-Item $Stamp -ErrorAction SilentlyContinue
    if (Test-Path $Stage) { Remove-Item $Stage -Recurse -Force }   # only our own stage folder
    $t = Get-Date
    $uat = @('BuildCookRun', "-project=$Root\Tree_of_Legends.uproject", '-nop4', '-utf8output', '-nocompileeditor', '-skipbuildeditor', '-installed', '-target=Tree_of_Legends',
             '-platform=Win64', '-clientconfig=Shipping', '-build', '-cook', '-stage', '-pak', '-iostore', '-compressed', '-zenstore', '-prereqs', '-nodebuginfo', '-nocompileuat', "-stagingdirectory=$Stage")
    $ErrorActionPreference = 'Continue'
    & "$Engine\Engine\Build\BatchFiles\RunUAT.bat" @uat | Tee-Object -FilePath $PackLog | Where-Object { $_ -match 'COMMAND STARTED|BUILD (SUCCESSFUL|FAILED)|Packages Cooked' } | ForEach-Object { Write-Host "  $_" }
    $code = $LASTEXITCODE; $ErrorActionPreference = 'Stop'
    if ($code -ne 0) { Select-String -Path $PackLog -Pattern 'error' | Select-Object -Last 8 | ForEach-Object { Write-Host "  $($_.Line)" }; Stop-Here "Pakowanie nie udalo sie (kod $code). Caly log: $PackLog" }
    Write-Host ("  czas: {0:n1} min" -f ((Get-Date) - $t).TotalMinutes)
}

Step 'Kontrola paczki'
$exe = "$Win\Tree_of_Legends\Binaries\Win64\Tree_of_Legends-Win64-Shipping.exe"; $toc = "$Win\Tree_of_Legends\Content\Paks\Tree_of_Legends-Windows.utoc"
foreach ($f in "$Win\Tree_of_Legends.exe", $exe, $toc) { if (-not (Test-Path $f)) { Stop-Here "Brakuje pliku: $f" } }
$text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($toc))
foreach ($m in $Maps) { if ($text.Contains("$m.umap")) { Write-Host "  mapa $m : jest" } else { Stop-Here "W paczce brakuje mapy $m. Dodaj ja: Project Settings > Packaging > List of maps to include." } }
$size = (Get-ChildItem $Win -Recurse -File | Where-Object Extension -ne '.pdb' | Measure-Object Length -Sum).Sum / 1MB
if ($SkipPack) { if (-not (Test-Path $Stamp)) { Stop-Here 'Nie ma sprawdzonej paczki. Uruchom bez -SkipPack.' }; $info = Get-Content $Stamp -Raw | ConvertFrom-Json }
else { $info = [pscustomobject]@{ version = $Version; commit = $Commit; dirty = $Dirty; time = (Get-Date -Format 'yyyy-MM-dd HH:mm') }; $info | ConvertTo-Json | Set-Content $Stamp -Encoding UTF8 }
$mark = if ($info.dirty) { ' + zmiany bez commita' } else { '' }
Write-Host ("  wersja {0}, commit {1}{2}, spakowana {3}, {4:n0} MB" -f $info.version, $info.commit, $mark, $info.time, $size)

if (-not $Description -and -not $NoUpload) { $Description = Read-Host "`nOpis builda (Enter = sama wersja)" }
$desc = ("{0} {1}{2} {3}" -f $info.version, $info.commit, $(if ($info.dirty) { '+' } else { '' }), $Description).Trim() -replace '["\\\r\n]', ' '
if ($Branch -eq 'default') { Stop-Here 'Galaz "default" (publiczna) ustawiasz recznie na stronie Steamworks.' }
if ($Branch -and $Branch -notmatch '^[\w.-]+$') { Stop-Here "Zla nazwa galezi: $Branch" }
$utf8 = New-Object Text.UTF8Encoding $false
[IO.File]::WriteAllText("$Work\depot_$DepotId.vdf", @"
"DepotBuildConfig"
{
	"DepotID" "$DepotId"
	"contentroot" "$Win"
	"FileMapping"
	{
		"LocalPath" "*"
		"DepotPath" "."
		"recursive" "1"
	}
	"FileExclusion" "*.pdb"
}
"@, $utf8)
[IO.File]::WriteAllText("$Work\app_$AppId.vdf", @"
"appbuild"
{
	"appid" "$AppId"
	"desc" "$desc"
	"buildoutput" "$Out"
	"contentroot" ""
	"setlive" "$Branch"
	"preview" "0"
	"local" ""
	"depots"
	{
		"$DepotId" "$Work\depot_$DepotId.vdf"
	}
}
"@, $utf8)
if ($NoUpload) { Write-Host "`nGotowe, bez wysylania: $Win" -ForegroundColor Green; exit 0 }

Step 'Wysylka na Steam'
$cmd = "$ContentBuilder\builder\steamcmd.exe"; if (-not (Test-Path $cmd)) { Stop-Here "Nie ma steamcmd: $cmd" }
Write-Host "  aplikacja $AppId, opis: $desc"
Write-Host $(if ($Branch) { "  UWAGA: po wyslaniu build bedzie od razu na galezi '$Branch'." } else { '  Gracze go nie dostana, dopoki nie ustawisz go na galezi w Steamworks.' })
if ((Read-Host 'Wyslac? (T/N)') -notmatch '^[tTyY]') { Write-Host 'Nie wyslano. Pozniej: PackAndUpload.ps1 -SkipPack'; exit 0 }
$acc = "$Work\account.txt"; $user = if (Test-Path $acc) { (Get-Content $acc -TotalCount 1).Trim() } else { (Read-Host 'Login Steam (konto z prawem do buildow)').Trim() }
if ($user -notmatch '^[\w.-]+$') { Stop-Here 'Zly login.' }
$log = "$Out\app_build_$AppId.log"; Remove-Item $log -ErrorAction SilentlyContinue
Write-Host '  Jesli Steam zapyta o haslo lub Steam Guard, wpisz je tutaj sam.'
$ErrorActionPreference = 'Continue'
& $cmd +login $user +run_app_build "$Work\app_$AppId.vdf" +quit   # not piped: the password prompt needs this console
$code = $LASTEXITCODE
$done = if (Test-Path $log) { Select-String -Path $log -Pattern 'Successfully finished AppID \d+ build \(BuildID (\d+)\)' | Select-Object -Last 1 }
if (-not $done) { Stop-Here "Steam nie potwierdzil wysylki (kod $code). Log: $log" }
Set-Content $acc $user -Encoding ASCII
Write-Host "`nWyslane. BuildID $($done.Matches[0].Groups[1].Value)" -ForegroundColor Green
if (-not $Branch) { Write-Host "Ustaw go na galezi: https://partner.steamgames.com/apps/builds/$AppId" }
