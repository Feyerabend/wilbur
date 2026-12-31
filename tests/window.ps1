# Opens the real window on Windows, uses the keyboard, and takes pictures of the screen.
param($Out)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Shot($name) {
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $m = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    [System.Drawing.Graphics]::FromImage($m).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $m.Save((Join-Path (Resolve-Path $Out) $name))
}
function Keys($k, $s) { [System.Windows.Forms.SendKeys]::SendWait($k); Start-Sleep $s }
$p = Start-Process .\wilbur.exe -ArgumentList 'www\index.html' -PassThru
Start-Sleep 6
(New-Object -ComObject WScript.Shell).AppActivate($p.Id) | Out-Null
Start-Sleep 1; Shot 'window1.png'
Keys '^l' 1; Keys '^a' 1; Keys ("$PWD\www\demo.html" -replace '([+^%~(){}])', '{$1}') 1; Keys '{ENTER}' 4
Keys '{PGDN}' 2; Shot 'window2.png'
Keys '%{LEFT}' 3; Keys '^{+}' 2; Shot 'window3.png'
if ($p.HasExited) { Write-Error "wilbur stopped: $($p.ExitCode)"; exit 1 }
$p.Kill()
