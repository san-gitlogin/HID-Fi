# R1 (Windows): the E1 survey with UI Automation instead of macOS accessibility. Metrics only.
# Run in the logged-on desktop session (companion/tests/windows/vm.sh desktop), not over plain ssh.
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]
$T = [System.Windows.Automation.ControlType]
$interactive = @($T::Button, $T::Edit, $T::MenuItem, $T::CheckBox, $T::ComboBox, $T::ListItem, $T::Hyperlink,
                 $T::TabItem, $T::RadioButton, $T::SplitButton, $T::Slider, $T::TreeItem, $T::Document)
function Survey($name, $proc) {
  $root = $null
  for ($i = 0; $i -lt 40 -and -not $root; $i++) {
    Start-Sleep -Milliseconds 250
    $p = Get-Process -Name $proc -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
    if ($p) { $root = $A::FromHandle($p.MainWindowHandle) }
  }
  if (-not $root) { "$name|no window"; return }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $walker = [System.Windows.Automation.TreeWalker]::ControlViewWalker
  $stack = New-Object System.Collections.Stack; $depth = New-Object System.Collections.Stack
  $stack.Push($root); $depth.Push(0)
  $nodes = 0; $inter = 0; $labelled = 0; $menus = 0; $chars = 0
  while ($stack.Count -gt 0 -and $nodes -lt 20000) {
    $e = $stack.Pop(); $d = [int]$depth.Pop(); $nodes++
    try { $ct = $e.Current.ControlType; $nm = $e.Current.Name } catch { continue }
    if ($interactive -contains $ct) { $inter++; if ($nm) { $labelled++; $chars += [Math]::Min($nm.Length, 40) + 8 } }
    if ($ct -eq $T::MenuItem) { $menus++ }
    if ($d -lt 40) { $c = $walker.GetFirstChild($e); while ($c) { $stack.Push($c); $depth.Push($d + 1); $c = $walker.GetNextSibling($c) } }
  }
  $ms = $sw.ElapsedMilliseconds
  $pct = if ($inter) { [int](100 * $labelled / $inter) } else { -1 }
  "$name|nodes=$nodes|interactive=$inter|labelled=$pct%|compact_chars=$chars|walk_ms=$ms|menu_items=$menus"
}
Start-Process notepad.exe;           Survey "Notepad" "Notepad"
Start-Process explorer.exe "C:\";    Survey "File Explorer" "explorer"
Start-Process calc.exe;              Survey "Calculator" "CalculatorApp"
Get-Process Notepad, CalculatorApp -ErrorAction SilentlyContinue | Stop-Process -Force
