# Lets the installed engine sing one line with every voice on this PC; needs no REAPER. Prints one line per voice. (ASCII only: Windows PowerShell)
# Three places in each note: Hz (how periodic: 1 = a clear pitch, near 0 = noise).
param([string]$Only = '*', [string]$Engine = (Get-ChildItem "$env:LOCALAPPDATA\UtauTrack\engine\*\UtauTrackEngine.exe" | Sort-Object LastWriteTime | Select-Object -Last 1).FullName)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.Encoding]::UTF8
Add-Type -TypeDefinition @'
using System;
public static class Sound {
    public static string Look(byte[] b, double start) {
        var x = new float[(b.Length - 8) / 4]; Buffer.BlockCopy(b, 8, x, 0, x.Length * 4);
        double sum = 0; foreach (var f in x) sum += f * f;
        string s = "rms " + Math.Sqrt(sum / Math.Max(1, x.Length)).ToString("0.000") + ", Hz";
        for (int n = 0; n < 4; n++) {
            s += " ";
            foreach (double at in new[] { .15, .25, .35 }) {
                int a = (int)((1 + at + n * .5 - start) * 44100); if (a < 0 || a + 3000 > x.Length) { s += "-/"; continue; }
                Func<int, double> r = l => { double c = 0, p = 1e-9, q = 1e-9; for (int i = 0; i < 2000; i++) { c += x[a + i] * x[a + i + l]; p += x[a + i] * x[a + i]; q += x[a + i + l] * x[a + i + l]; } return c / Math.Sqrt(p * q); };
                double top = 0; for (int l = 88; l < 500; l++) top = Math.Max(top, r(l));
                double hz = 0; for (int l = 88; l < 499 && hz == 0; l++) { double c = r(l); if (c > .9 * top && c >= r(l - 1) && c >= r(l + 1)) hz = 44100.0 / l; }
                s += hz.ToString("0") + "(" + top.ToString("0.00") + ")/";
            }
        }
        return s;
    }
}
'@
$listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Loopback, 0); $listener.Start()
$process = Start-Process -FilePath $Engine -ArgumentList $listener.LocalEndpoint.Port, 'tok' -WindowStyle Hidden -PassThru
$client = $listener.AcceptTcpClient(); $client.ReceiveTimeout = 120000
$reader = New-Object IO.BinaryReader $client.GetStream(); $writer = New-Object IO.BinaryWriter $client.GetStream()
function Frame { $n = $reader.ReadInt32(); $k = $reader.ReadByte(); $b = $reader.ReadBytes($n - 1); if ($k -eq 74) { [Text.Encoding]::UTF8.GetString($b) | ConvertFrom-Json } else { , $b } }
function Send($m) { $b = [Text.Encoding]::UTF8.GetBytes(($m | ConvertTo-Json -Depth 5 -Compress)); $writer.Write([int]($b.Length + 1)); $writer.Write([byte]74); $writer.Write($b); $writer.Flush() }
$null = Frame; $voices = Frame
"$($voices.voices.Count) voices in $($voices.folder). Wanted Hz: 262 294 330 262"
$words = [string][char]0x304B, [string][char]0x3089, [string][char]0x304D, [string][char]0x3089; $pitches = 60, 62, 64, 60; $seq = 0
foreach ($voice in $voices.voices) {
    if ($voice.name -notlike $Only) { continue }
    $seq++; $clock = [Diagnostics.Stopwatch]::StartNew(); $start = 0; $sound = @(); $plan = $null; $problem = ''
    $notes = 0..3 | ForEach-Object { @{ s = 1 + $_ * .5; e = 1.5 + $_ * .5; p = $pitches[$_]; v = 100; l = $words[$_] } }
    Send @{ type = 'song'; seq = $seq; singer = $voice.id; bpm = 120; notes = @($notes) }
    while ($true) {
        $f = Frame
        if ($f -is [byte[]]) { $sound += [Sound]::Look($f, $start); continue }
        if ($f.type -eq 'plan') { $plan = $f; if ($f.phrases) { $start = $f.phrases[0].start } }
        if ($f.type -eq 'error') { $problem = $f.message }
        if (($f.type -eq 'done' -or $f.type -eq 'error') -and $f.seq -eq $seq) { break }
        if ($f.type -eq 'plan' -and -not $f.phrases) { $problem = 'nothing to sing'; break }
    }
    "{0} [{1}] {2} / {3} bad:{4} {5} {6} {7}ms" -f $voice.name, $voice.kind, $plan.phonemizer, $plan.renderer, ($plan.bad -join ','), ($sound -join ' | '), $problem, $clock.ElapsedMilliseconds
}
$client.Close(); if (-not $process.WaitForExit(10000)) { 'The engine did not end' }
