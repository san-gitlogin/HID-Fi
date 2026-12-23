# The policy's PowerShell reader against PowerShell's own parser (run in the VM by policy_parser.sh). For every text the
# policy could read: each command, method call, .NET member and file redirection Windows finds must be known to it.
# Nothing is run: the texts are only parsed.
param([string]$In, [string]$Out)
$ErrorActionPreference = 'Stop'
$list = [IO.File]::ReadAllText($In, [Text.Encoding]::UTF8) | ConvertFrom-Json
$res = foreach ($e in $list) {
  $tok = $null; $err = $null
  $ast = [Management.Automation.Language.Parser]::ParseInput($e.t, [ref]$tok, [ref]$err)
  # A few broken texts leave its parser with nothing at all: nothing would run.
  if ($null -eq $ast) { [pscustomobject]@{ errors = 1; cmds = @(); calls = @(); files = 0 }; continue }
  $cmds = @($ast.FindAll({ param($n) $n -is [Management.Automation.Language.CommandAst] }, $true) | ForEach-Object {
      $n = $_.GetCommandName(); if ($null -eq $n) { '<run time>' } else { $n } })
  $calls = @($ast.FindAll({ param($n) $n -is [Management.Automation.Language.InvokeMemberExpressionAst] }, $true) | ForEach-Object {
      [string]$_.Member.Extent.Text })
  $files = @($ast.FindAll({ param($n) $n -is [Management.Automation.Language.FileRedirectionAst] }, $true)).Count
  [pscustomobject]@{ errors = @($err).Count; cmds = $cmds; calls = $calls; files = $files }
}
[IO.File]::WriteAllText($Out, (ConvertTo-Json @($res) -Depth 5 -Compress))
