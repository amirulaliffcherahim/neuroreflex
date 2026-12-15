# Drives NeuroReflexSimulator.exe: launches it, posts key messages straight to
# its window (no focus needed), samples pixels to know which screen is up, and
# saves a client-area screenshot per step. Exit code 0 only if every check holds.
# Usage: powershell -File drive.ps1 -OutDir <dir> [-Reaction 260]
param([string]$OutDir = "$PSScriptRoot\shots", [int]$Reaction = 260, [switch]$Full, [int[]]$History = @())

# Optional: seed the simulator's saved history (median ms per past test) so the
# result is judged against a personal normal. Writes the NRR2 file: header,
# 14 x 8-byte entries, FNV-1a checksum.
function Fnv([byte[]]$b) {
    $h = [uint64]2166136261
    foreach ($x in $b) {
        $h = [uint64]($h -bxor [uint64]$x)
        $h = [uint64](($h * [uint64]16777619) -band [uint64]4294967295)
    }
    [uint32]$h
}
function SeedHistory([int[]]$medians) {
    Remove-Item "$fsRoot\history.bin" -ErrorAction SilentlyContinue
    $ms = New-Object IO.MemoryStream; $bw = New-Object IO.BinaryWriter $ms
    $bw.Write([byte][char]'N'); $bw.Write([byte][char]'R'); $bw.Write([byte][char]'R'); $bw.Write([byte][char]'2')
    $bw.Write([byte]$medians.Count); $bw.Write([byte]10); $bw.Write([byte]0); $bw.Write([byte]0)
    $avg = if ($medians.Count) { ($medians | Measure-Object -Average).Average } else { 0 }
    for ($i = 0; $i -lt 14; $i++) {
        $m = if ($i -lt $medians.Count) { $medians[$i] } else { 0 }
        $st = if ($i -lt $medians.Count) { if ($m -gt $avg * 1.08) { 4 } elseif ($m -lt $avg * 0.96) { 2 } else { 3 } } else { 0 }
        $bw.Write([uint16]$m); $bw.Write([byte]0x80); $bw.Write([byte]0)
        $bw.Write([byte]0xFF); $bw.Write([byte]0xFF); $bw.Write([byte]0xFF); $bw.Write([byte]$st)
    }
    $body = $ms.ToArray()
    $bw.Write([uint32](Fnv $body)); $bw.Flush()
    [IO.File]::WriteAllBytes("$fsRoot\history.bin", $ms.ToArray())
}
$fsRoot = Resolve-Path "$PSScriptRoot\..\..\Software" | % { Join-Path $_ "Output" }
New-Item -ItemType Directory -Force $fsRoot | Out-Null
if ($History.Count) { SeedHistory $History } else { Remove-Item "$fsRoot\history.bin" -ErrorAction SilentlyContinue }

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref P p);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
  public struct R { public int L, T, Rt, B; }
  public struct P { public int X, Y; }
}
"@

$exe = Resolve-Path "$PSScriptRoot\..\..\Software\Apps\LVGL-GUI\simulator\build\bin\NeuroReflexSimulator.exe"
New-Item -ItemType Directory -Force $OutDir | Out-Null
Remove-Item "$OutDir\*.png" -ErrorAction SilentlyContinue
$p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -PassThru -RedirectStandardOutput "$OutDir\sim.log" -RedirectStandardError "$OutDir\sim.err"
$script:fail = @()

function Check([bool]$ok, [string]$what) {
    if ($ok) { "  ok   $what" } else { "  FAIL $what"; $script:fail += $what }
}
function Grab {
    # PrintWindow = the window's own client pixels. Robust under DPI scaling
    # and a locked/headless desktop, where CopyFromScreen grabs the lock screen.
    $r = New-Object W+R
    for ($i = 0; $i -lt 5 -and $r.Rt -le 0; $i++) {
        [void][W]::GetClientRect($h, [ref]$r)
        if ($r.Rt -le 0) {
            Start-Sleep -Milliseconds 200
            $p.Refresh()
            if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $h = $p.MainWindowHandle }
        }
    }
    if ($r.Rt -le 0) { throw "window has no client area" }
    $bmp = New-Object Drawing.Bitmap $r.Rt, $r.B
    $g = [Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc()
    [void][W]::PrintWindow($h, $hdc, 1)          # PW_CLIENTONLY
    $g.ReleaseHdc($hdc); $g.Dispose(); $bmp
}
function Shot([string]$name) { $b = Grab; $b.Save("$OutDir\$name.png", [Drawing.Imaging.ImageFormat]::Png); $b.Dispose() }
# Dominant colour class of the screen centre: GREEN, BLACK or OTHER.
function Bg {
    $b = Grab; $green = 0; $dark = 0; $n = 0
    for ($yi = 3; $yi -le 7; $yi++) { for ($xi = 3; $xi -le 7; $xi++) {
        $c = $b.GetPixel([int]($b.Width * $xi / 10), [int]($b.Height * $yi / 10))
        if ($c.G -gt 140 -and $c.R -lt 80 -and $c.B -lt 80) { $green++ }
        if ($c.R + $c.G + $c.B -lt 160) { $dark++ }
        $n++
    } }
    $b.Dispose()
    if ($green -ge 8) { "GREEN" } elseif ($dark -ge 10) { "BLACK" } else { "OTHER" }
}
# SDL reads WM_KEYDOWN/WM_KEYUP; hold time is the press length.
function Tap([char]$k, [int]$holdMs = 60) {
    # SDL builds the key from the scancode in lParam bits 16-23, so send a real one.
    $vk = [uint32][char]::ToUpper($k)
    $sc = [W]::MapVirtualKey($vk, 0)
    $down = [IntPtr](1 -bor ($sc -shl 16))
    $up   = [IntPtr]([int64](1 -bor ($sc -shl 16) -bor 0xC0000000))
    [void][W]::PostMessage($h, 0x0100, [IntPtr][int]$vk, $down)
    Start-Sleep -Milliseconds $holdMs
    [void][W]::PostMessage($h, 0x0101, [IntPtr][int]$vk, $up)
}
# A fingerprint of the picture, so a step can prove the screen really changed.
function Sig {
    $b = Grab; $sum = 0L; $n = 0
    for ($y = 0; $y -lt $b.Height; $y += 6) { for ($x = 0; $x -lt $b.Width; $x += 6) {
        $c = $b.GetPixel($x, $y); $sum = ($sum * 31 + $c.R * 3 + $c.G * 5 + $c.B * 7) % 1000000007; $n++ } }
    $b.Dispose(); $sum
}
function HapticChecks([bool]$expectBuzzer) {
    "== haptics reached the kernel (log is flushed on exit)"
    $null = $p.WaitForExit(3000)
    $logText = [string](Get-Content "$OutDir\sim.log" -Raw)
    Check ([bool]($logText -match "Mock\.Vibro::play")) "service played vibro"
    Check ([bool]($logText -match "effect=4,")) "stimulus cue is the SHARP_CLICK effect (4)"
    Check ([bool]($logText -match "effect=10,")) "early press cue is the DOUBLE_CLICK effect (10)"
    if ($expectBuzzer) { Check ([bool]($logText -match "Mock\.Buzzer::play")) "service played the buzzer (lapse / done cues)" }
    return $logText
}
function BacklightChecks([string]$logText) {
    "== backlight timeline"
    $req = [regex]::Matches($logText, 'NR-BACKLIGHT on (\d+)') | ForEach-Object { [int]$_.Groups[1].Value }
    Check ($req.Count -ge 2) "backlight requests reached the kernel ($($req.Count))"
    Check ($req.Count -gt 0 -and $req[0] -eq 15000) "first request is the 15 s session pulse (intro is silent)"
    Check ([bool]($req -contains 15000)) "session armed a 15 s pulse"
    Check (-not ($req -contains 0)) "never used the unbounded 0 timeout"
    Check ($req.Count -gt 0 -and $req[$req.Count - 1] -eq 5000) "leaving restored the 5 s timeout"
}
try {
    $h = [IntPtr]::Zero
    for ($i = 0; $i -lt 50; $i++) {
        Start-Sleep -Milliseconds 200; $p.Refresh()
        $cand = $p.MainWindowHandle
        if ($cand -ne [IntPtr]::Zero) {
            $r = New-Object W+R; [void][W]::GetClientRect($cand, [ref]$r)
            if ($r.Rt -gt 0) { $h = $cand; break }
        }
    }
    if ($h -eq [IntPtr]::Zero) { throw "no window" }
    Start-Sleep -Milliseconds 1500                       # let the first frame paint

    "== intro"
    Shot "01_intro"; $introSig = Sig
    Check ((Bg) -eq "BLACK") "intro background is black"

    "== settings and baseline reset confirmation"
    Tap '2'; Start-Sleep -Milliseconds 400
    Shot "02_settings"; $setSig = Sig
    Check ($setSig -ne $introSig) "L2 opens SETTINGS (screen changes)"
    Check ((Bg) -eq "BLACK") "settings background is black"
    Tap '3'; Start-Sleep -Milliseconds 300; Shot "03_settings_up"
    Check ((Sig) -ne $setSig) "R1 raises the DRAINED threshold"
    Tap '1'; Start-Sleep -Milliseconds 300; Shot "04_settings_back"
    Check ((Sig) -eq $setSig) "L1 lowers it back (same frame)"
    Tap '2'; Start-Sleep -Milliseconds 250; Shot "05_reset_armed"
    Check ((Sig) -ne $setSig) "L2 asks for a second press before resetting"
    Tap '4'; Start-Sleep -Milliseconds 300
    Check ((Sig) -eq $introSig) "R2 leaves settings without changing anything"

    "== start, wait"
    Tap '3'; Start-Sleep -Milliseconds 500
    Shot "06_wait"; $waitSig = Sig
    Check ($waitSig -ne $introSig) "R1 changes the screen (intro -> WAIT)"
    Check ((Bg) -eq "BLACK") "wait screen is black (no stimulus yet)"

    "== too early"
    Tap '1'; Start-Sleep -Milliseconds 250
    Shot "07_too_soon"; $earlySig = Sig
    Check ($earlySig -ne $waitSig) "early press shows TOO SOON (screen changes)"
    Check ((Bg) -eq "BLACK") "early press does not trigger GO"

    "== wait for GO"
    $t0 = Get-Date; $seen = $false
    while (((Get-Date) - $t0).TotalSeconds -lt 16 -and -not $seen) { Start-Sleep -Milliseconds 30; $seen = ((Bg) -eq "GREEN") }
    Check $seen "GO (green) appears within the delay window"
    if ($seen) {
        $goAt = Get-Date
        Start-Sleep -Milliseconds ([Math]::Max(0, $Reaction - 120))
        Shot "04_go"
        Tap '2' 40
        $elapsed = ((Get-Date) - $goAt).TotalMilliseconds
        Start-Sleep -Milliseconds 300
        Shot "05_feedback"
        Check ((Bg) -eq "BLACK") "feedback screen leaves the green GO"
        "  (driver reaction about $([int]$elapsed) ms)"
    }

    if ($Full) {
        "== full 3-minute session, answering every GO in about $Reaction ms"
        $t0 = Get-Date; $answered = 0; $prev = ""; $resultSeen = $false
        while (((Get-Date) - $t0).TotalSeconds -lt 260) {
            Start-Sleep -Milliseconds 25
            $bg = Bg
            if ($bg -eq "GREEN" -and $prev -ne "GREEN") {
                Start-Sleep -Milliseconds ([Math]::Max(0, $Reaction - 60))
                Tap '2' 30; $answered++
            }
            $prev = $bg
            if ($answered -ge 8 -and ((Get-Date) - $t0).TotalSeconds -gt 185) {
                # past 3 minutes the engine should be heading for DONE
                if (Select-String -Path "$OutDir\sim.log" -Pattern "RESULT" -Quiet) { break }
            }
        }
        Start-Sleep -Milliseconds 1500
        Shot "08_result"
        Tap '2'; Start-Sleep -Milliseconds 400; Shot "09_trend"
        Tap '2'; Start-Sleep -Milliseconds 400; Shot "10_details"
        Tap '2'; Start-Sleep -Milliseconds 400
        Check ([IO.File]::Exists("$fsRoot\history.bin")) "service saved the test to history.bin"
        $hb = [IO.File]::ReadAllBytes("$fsRoot\history.bin")
        Check ($hb.Length -eq 124) "history.bin is the NRR2 124-byte image"
        Check ([Text.Encoding]::ASCII.GetString($hb, 0, 4) -eq 'NRR2') "history.bin carries the NRR2 magic"
        "  answered $answered stimuli in $([int]((Get-Date) - $t0).TotalSeconds) s"
        Check ($answered -ge 15) "session produced a realistic number of trials"
        Check ($answered -le 80) "session did not overrun the trial buffer"
        $resultSig = Sig
        Tap '4'; Start-Sleep -Milliseconds 500; $p.Refresh()
        Check (-not $p.HasExited) "R2 on the result screen returns to intro (does not exit)"
        Check ((Sig) -ne $resultSig) "result back changes to the intro frame"

        "== baseline reset confirmation after the run"
        Tap '2'; Start-Sleep -Milliseconds 300
        Tap '2'; Start-Sleep -Milliseconds 250; Shot "11_reset_armed"; $armedSig = Sig
        Tap '2'; Start-Sleep -Milliseconds 300; Shot "12_reset_done"
        Check ((Sig) -ne $armedSig) "second L2 confirms the reset (screen changes)"
        Tap '4'; Start-Sleep -Milliseconds 300          # settings -> intro
        Tap '4'; Start-Sleep -Milliseconds 800; $p.Refresh()
        Check $p.HasExited "R2 on intro exits the app"
        $logText = HapticChecks $true
        BacklightChecks $logText

        "== simulated restart: history details from disk only"
        $p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -PassThru -RedirectStandardOutput "$OutDir\sim2.log" -RedirectStandardError "$OutDir\sim2.err"
        $h = [IntPtr]::Zero
        for ($i = 0; $i -lt 50; $i++) {
            Start-Sleep -Milliseconds 200; $p.Refresh()
            $cand = $p.MainWindowHandle
            if ($cand -ne [IntPtr]::Zero) {
                $r = New-Object W+R; [void][W]::GetClientRect($cand, [ref]$r)
                if ($r.Rt -gt 0) { $h = $cand; break }
            }
        }
        if ($h -eq [IntPtr]::Zero) { throw "no window after restart" }
        Start-Sleep -Milliseconds 1200
        Shot "13_reopened_intro"
        Tap '1'; Start-Sleep -Milliseconds 400; Shot "14_history_trend"; $trendSig = Sig
        Check ($trendSig -ne $introSig) "L1 opens saved HISTORY after restart"
        Tap '3'; Start-Sleep -Milliseconds 400; Shot "15_history_details"; $detailSig = Sig
        Check ($detailSig -ne $trendSig) "R1 opens DETAILS for the selected saved run"
        Check ((Bg) -eq "BLACK") "history details background is black"
        Tap '4'; Start-Sleep -Milliseconds 300
        Tap '4'; Start-Sleep -Milliseconds 300
        Tap '4'; Start-Sleep -Milliseconds 800; $p.Refresh()
        Check $p.HasExited "R2 exits from intro after the history visit"
        $log2 = [string](Get-Content "$OutDir\sim2.log" -Raw)
        Check (-not ($log2 -match 'NR-BACKLIGHT on 15000')) "intro/history emitted no session pulse"
        if ($script:fail.Count) { "FAILED: $($script:fail.Count)"; exit 1 } else { "ALL PASSED"; exit 0 }
    }

    "== cancel"
    Tap '4'; Start-Sleep -Milliseconds 400
    Shot "06_cancelled"; $cancelSig = Sig
    Check ($cancelSig -eq $introSig) "R2 mid-run returns to the intro, same picture"
    Check (-not $p.HasExited) "R2 mid-run cancels without closing the app"

    "== exit from intro"
    Tap '4'; Start-Sleep -Milliseconds 800
    $p.Refresh()
    Check $p.HasExited "R2 on intro exits the app"
    HapticChecks $false
}
catch { $script:fail += $_.Exception.Message; "ERROR $($_.Exception.Message)" }
finally { if (-not $p.HasExited) { $p.Kill() } }

if ($script:fail.Count) { "FAILED: $($script:fail.Count)"; exit 1 } else { "ALL PASSED"; exit 0 }





