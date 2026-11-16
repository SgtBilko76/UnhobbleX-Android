param([string]$Executable=(Join-Path $PSScriptRoot '../tools/UnhobbleX/UnhobbleX.exe'))
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Windows.Forms
[Windows.Forms.Application]::EnableVisualStyles()
. "$PSScriptRoot/Show-OffscreenForm.ps1"
$a=[Reflection.Assembly]::LoadFile([IO.Path]::GetFullPath($Executable))
$flags=[Reflection.BindingFlags]'Instance,Static,Public,NonPublic'
$t=$a.GetType('UnhobbleX.MainForm');$s=$a.GetType('UnhobbleX.ShortcutSettings')
$root=Join-Path $PSScriptRoot ('results/shortcuts-'+[Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $root|Out-Null
$settingsPath=Join-Path $root 'shortcuts.txt'
$s.GetField('PathOverride',$flags).SetValue($null,$settingsPath)
$t.GetField('SettingsPathOverride',$flags).SetValue($null,(Join-Path $root 'panel.json'))
function F($o,$n){return ,$o.GetType().GetField($n,$flags).GetValue($o)}
function C($o,$n,$argsList=@()){return $o.GetType().GetMethod($n,$flags).Invoke($o,$argsList)}
function Load {return $s.GetMethod('Load',$flags).Invoke($null,@())}
$checks=0
function Require($b,$m){$script:checks++;if(!$b){throw $m}}
function Key($button,$value){$event=[Windows.Forms.KeyEventArgs]::new([Windows.Forms.Keys]$value);[Windows.Forms.Control].GetMethod('OnKeyDown',$flags).Invoke($button,@($event))|Out-Null;return $event}
$defaults=Load
foreach($i in 0..3){Require (C $defaults 'IsEnabled' @($i)) 'F5-F8 must default on'}
foreach($i in 4..6){Require (!(C $defaults 'IsEnabled' @($i))) 'Optional global shortcuts must default off'}
foreach($i in 7..14){Require (C $defaults 'IsEnabled' @($i)) 'Pro Max flight controls must default on'}
C $defaults 'Save'|Out-Null
$saved=[IO.File]::ReadAllText($settingsPath)
$duplicate=Load;(F $duplicate 'Values')[1]=0x10074
$rejected=$false;try {C $duplicate 'Save'|Out-Null}catch{$rejected=$true}
Require $rejected 'Duplicate enabled key was saved'
Require ([IO.File]::ReadAllText($settingsPath) -ceq $saved) 'Rejected save changed the file'
[IO.File]::WriteAllText($settingsPath,"UnhobbleX shortcuts 1`nflight 1`n0 65536`n")
Require ((F (Load) 'Values')[0] -eq 0x10074) 'Malformed file did not fall back to defaults'
C $defaults 'Save'|Out-Null
$form=[Activator]::CreateInstance($t,[object[]]@($false,$false))
try {
    Show-OffscreenForm $form;(F $form 'timer').Stop();C $form 'OpenAdvanced'|Out-Null
    (F $form 'btnShortcuts').PerformClick()
    $editor=F $form 'shortcutEditor';$buttons=F $editor 'keys';$enabled=F $editor 'enabled'
    Require $editor.Visible 'Shortcuts are not visible inside Extra settings'
    Require ($editor.Parent -eq (F $form 'leftContent')) 'Shortcuts escaped the scrolling settings pane'
    foreach($w in @(320,440,640)) {
        C $editor 'Arrange' @($w)|Out-Null
        foreach($control in $editor.Controls){Require ($control.Left -ge 0 -and $control.Right -le $w) 'Shortcut controls extend outside the available width'}
    }
    $editor.GetType().GetField('ScaleFactor',$flags).SetValue($editor,[single]1.5)
    C $editor 'Arrange' @(320)|Out-Null
    Require ($editor.Width -eq 480) 'Shortcut layout did not scale for DPI'
    foreach($control in $editor.Controls){Require ($control.Right -le 480) 'Shortcut controls overflow at 150% DPI'}
    $editor.GetType().GetField('ScaleFactor',$flags).SetValue($editor,[single]1)
    C $editor 'Arrange' @(440)|Out-Null
    $buttons[0].PerformClick()
    Require (C $editor 'get_Capturing') 'Key capture did not start'
    Require (!((F $form 'shortcutRegistered') -contains $true)) 'Panel hotkeys stayed registered during capture'
    Key $buttons[0] ([int][Windows.Forms.Keys]::Control -bor [int][Windows.Forms.Keys]::K)|Out-Null
    Require ((F (F $editor 'Settings') 'Values')[0] -eq 0x1024b) 'Modified key was not captured'
    Require ((F (Load) 'Values')[0] -eq 0x1024b) 'Shortcut was not persisted immediately'
    $buttons[1].PerformClick();Key $buttons[1] ([int][Windows.Forms.Keys]::Control -bor [int][Windows.Forms.Keys]::K)|Out-Null
    Require ((F (Load) 'Values')[1] -eq 0x10075) 'Duplicate key was accepted by the editor'
    Require ((F $editor 'note').Text.Contains('same key')) 'Duplicate warning is missing'
    $buttons[0].PerformClick();Key $buttons[0] ([int][Windows.Forms.Keys]::Escape)|Out-Null
    Require (!(C $editor 'get_Capturing')) 'Esc did not cancel capture'
    Require ((F (Load) 'Values')[0] -eq 0x1024b) 'Cancel changed the shortcut'
    $enabled[0].Checked=$false
    $event=Key $form ([int][Windows.Forms.Keys]::Control -bor [int][Windows.Forms.Keys]::K)
    Require (!$event.Handled) 'Disabled shortcut still ran through the local fallback'
    Require ($null -eq $enabled[6] -and $null -eq $buttons[6]) 'Private recorder controls remain in the app'
    $legacy=Load;(F $legacy 'Values')[6]=0x10078;C $legacy 'Save'|Out-Null
    Require (!(C (Load) 'IsEnabled' @(6))) 'Legacy recorder binding remained enabled in public settings'
    (F $editor 'flight').Checked=$false
    Require (!(C (Load) 'IsEnabled' @(7))) 'Flight disable did not persist'
    (F $editor 'flight').Checked=$true
    Require (C (Load) 'IsEnabled' @(7)) 'Flight enable did not persist'
    Require $buttons[10].Enabled 'Flight keys remain disabled in the editor'
    $buttons[10].PerformClick();Key $buttons[10] ([int][Windows.Forms.Keys]::Menu)|Out-Null
    Require ((F (Load) 'Values')[10] -eq 0x10012) 'Modifier-only flight control was not captured'
    (F $editor 'resets')[0].PerformClick()
    Require ((F (Load) 'Values')[0] -eq 0x10074) 'Per-action reset failed'
    (F $editor 'reset').PerformClick()
    Require ((F (Load) 'Flight') -and !(C (Load) 'IsEnabled' @(6))) 'Reset did not restore flight-on and recorder-off defaults'
    # The main Defaults button must reset persisted keys even with their section closed.
    $buttons[1].PerformClick();Key $buttons[1] ([int][Windows.Forms.Keys]::F10)|Out-Null
    $enabled[0].Checked=$false;$enabled[4].Checked=$true
    (F $editor 'flight').Checked=$false
    (F $form 'chkFKeys').Checked=$false
    (F $form 'btnShortcuts').PerformClick()
    Require (!$editor.Visible) 'Shortcut section did not close before the main Defaults test'
    (F $form 'btnDefaults').PerformClick()
    $restored=Load
    foreach($i in 0..14){Require ((F $restored 'Values')[$i] -eq (F $defaults 'Values')[$i]) "Main Defaults did not restore shortcut $i"}
    Require (F $restored 'Flight') 'Main Defaults left flight shortcuts disabled'
    Require ((F $form 'chkFKeys').Checked) 'Main Defaults left panel shortcuts disabled'
    Require ((F (F $editor 'Settings') 'Values')[1] -eq 0x10075 -and !$enabled[4].Checked -and (F $editor 'flight').Checked) 'Main Defaults did not refresh shortcut controls'
    (F $form 'btnShortcuts').PerformClick()
    # An app may reserve a global key on the host; retain an actual warning in the UI,
    # but use the normal help text for the layout artifact.
    $editor.GetType().GetField('RegistrationWarning',$flags).SetValue($editor,'')
    C $editor 'RefreshValues'|Out-Null
    C $editor 'Arrange' @(440)|Out-Null
    $bitmap=[Drawing.Bitmap]::new(440,$editor.Height)
    try {$editor.DrawToBitmap($bitmap,[Drawing.Rectangle]::new(0,0,$bitmap.Width,$bitmap.Height));$bitmap.Save((Join-Path $root 'keyboard-shortcuts.png'))}finally{$bitmap.Dispose()}
    Write-Output "PASS: $checks shortcut settings/UI checks. Preview: $root/keyboard-shortcuts.png"
}finally{$form.Dispose()}
