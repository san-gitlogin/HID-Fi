# Windows 11's Notepad corrects words by itself (deben -> Deben, xiang -> Xiang), typed with plain keys too (2026-12-26). Off, before
# insert_ime.py --every-language, or 81 of 893 texts come out 'wrong' that are not. Only for the test Windows; run it on its desktop.
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
$A=[Windows.Automation.AutomationElement]; $T=[Windows.Automation.TreeScope]
Start-Process notepad; Start-Sleep 12
$w=$A::RootElement.FindAll($T::Children,[Windows.Automation.Condition]::TrueCondition) | ?{$_.Current.ClassName -eq 'Notepad'} | select -first 1
function all { $w.FindAll($T::Descendants,[Windows.Automation.Condition]::TrueCondition) }
$s=all | ?{$_.Current.AutomationId -match 'Settings' -or $_.Current.Name -eq 'Settings'} | select -first 1
"settings: $($s.Current.Name) $($s.Current.AutomationId)"
$s.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke(); Start-Sleep 5
foreach($n in 1,2){ foreach($e in all){ $p=$null; if($e.TryGetCurrentPattern([Windows.Automation.TogglePattern]::Pattern,[ref]$p)){ "toggle: $($e.Current.Name) = $($p.Current.ToggleState)"; if($e.Current.Name -match 'utocorrect|Spell' -and $p.Current.ToggleState -eq 'On'){ $p.Toggle(); Start-Sleep 1; "   now $($p.Current.ToggleState)" } } }; Start-Sleep 2 }
$w.GetCurrentPattern([Windows.Automation.WindowPattern]::Pattern).Close()
