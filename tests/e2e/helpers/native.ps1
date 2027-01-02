# Purpose: act on the native (non-page) UI of the TEST browser only: click a button by its name, or
# save a picture of its window. Only windows of the given process ids are searched or captured.
param(
    [Parameter(Mandatory = $true)][ValidateSet('click', 'capture')][string]$Action,
    [Parameter(Mandatory = $true)][string]$ProcessIds,
    # click: the button name. capture: the .png file to write.
    [Parameter(Mandatory = $true)][string]$Value
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing
$ids = @($ProcessIds -split ',' | ForEach-Object { [int]$_ })
$auto = [Windows.Automation.AutomationElement]

# Why: top-level windows of our own processes, so another browser can never be touched.
function Get-Window {
    $all = $auto::RootElement.FindAll([Windows.Automation.TreeScope]::Children, [Windows.Automation.Condition]::TrueCondition)
    return @($all | Where-Object { $ids -contains $_.Current.ProcessId })
}

if ($Action -eq 'click') {
    $cond = New-Object Windows.Automation.AndCondition(
        (New-Object Windows.Automation.PropertyCondition($auto::NameProperty, $Value)),
        (New-Object Windows.Automation.PropertyCondition($auto::ControlTypeProperty, [Windows.Automation.ControlType]::Button)))
    # Why: the bubble appears a moment after the page load; give up after 20 s.
    $end = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $end) {
        foreach ($w in Get-Window) {
            $button = $w.FindFirst([Windows.Automation.TreeScope]::Descendants, $cond)
            if ($button) {
                $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
                exit 0
            }
        }
        Start-Sleep -Milliseconds 500
    }
    Write-Error "no button named '$Value' in the test browser"
    exit 1
}

# Why PrintWindow and not a screen grab: a grab could include the owner's other windows.
Add-Type -Namespace Eg -Name Win32 -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool PrintWindow(System.IntPtr hwnd, System.IntPtr hdc, uint flags);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
'@
[void][Eg.Win32]::SetProcessDPIAware()
$window = Get-Window | Sort-Object { $_.Current.BoundingRectangle.Width } -Descending | Select-Object -First 1
if (-not $window) { Write-Error 'the test browser has no window'; exit 1 }
$rect = $window.Current.BoundingRectangle
$bitmap = New-Object Drawing.Bitmap([int]$rect.Width, [int]$rect.Height)
$graphics = [Drawing.Graphics]::FromImage($bitmap)
$hdc = $graphics.GetHdc()
# 2 = PW_RENDERFULLCONTENT, needed for GPU-drawn windows.
$ok = [Eg.Win32]::PrintWindow([IntPtr]$window.Current.NativeWindowHandle, $hdc, 2)
$graphics.ReleaseHdc($hdc)
if ($ok) { $bitmap.Save($Value, [Drawing.Imaging.ImageFormat]::Png) }
$graphics.Dispose()
$bitmap.Dispose()
if (-not $ok) { Write-Error 'PrintWindow failed'; exit 1 }
exit 0
