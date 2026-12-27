$s='\\host.lan\Data'
while ($true) {
  Set-Content "$s\out\alive.txt" (Get-Date -Format o)
  foreach ($f in (Get-ChildItem "$s\cmd" -Filter *.ps1 | Sort-Object Name)) {
    if (Test-Path "$s\out\$($f.BaseName).done") { continue }
    $l="$env:TEMP\$($f.Name)"; Copy-Item $f.FullName $l -Force
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $l 2>&1 | Out-File -Encoding utf8 "$s\out\$($f.BaseName).log"
    Set-Content "$s\out\$($f.BaseName).done" "$LASTEXITCODE"
  }
  Start-Sleep 1
}
