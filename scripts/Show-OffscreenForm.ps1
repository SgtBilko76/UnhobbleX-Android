# Render WinForms controls without activating a window or automating desktop input.
if (-not ('UnhobbleXOffscreenWindow' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class UnhobbleXOffscreenWindow {
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll")] public static extern int SetWindowLong(IntPtr window, int index, int value);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
'@
}
function Show-OffscreenForm([Windows.Forms.Form]$Window) {
    $Window.ShowInTaskbar=$false
    $Window.StartPosition='Manual'
    $Window.Location=New-Object Drawing.Point(-32000,-32000)
    $handle=$Window.Handle
    $style=[UnhobbleXOffscreenWindow]::GetWindowLong($handle,-20)
    [void][UnhobbleXOffscreenWindow]::SetWindowLong($handle,-20,($style -bor 0x08000000)) # WS_EX_NOACTIVATE
    $Window.Show()
    if([UnhobbleXOffscreenWindow]::GetForegroundWindow() -eq $handle){throw 'Offscreen rendering activated the app window'}
}
