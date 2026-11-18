param(
  [Parameter(Mandatory = $true)][string[]]$Paths
)

function Convert-Indent4To2([string]$text) {
  $lines = $text -split "`n", -1
  $out = New-Object System.Collections.Generic.List[string]
  foreach ($line in $lines) {
    if ($line -match '^( *)(.*)$') {
      $spaces = $Matches[1]
      $rest = $Matches[2]
      $level = [int][Math]::Floor($spaces.Length / 4)
      $rem = $spaces.Length % 4
      $out.Add(('{0}{1}{2}' -f ('  ' * $level), (' ' * $rem), $rest))
    } else {
      $out.Add($line)
    }
  }
  return ($out -join "`n")
}

function Convert-Allman([string]$text) {
  $lines = $text -split "`n", -1
  $out = New-Object System.Collections.Generic.List[string]
  for ($i = 0; $i -lt $lines.Count; $i++) {
    $line = $lines[$i]
    $trimmed = $line.TrimStart()
    if (-not $trimmed -or $trimmed.StartsWith('#') -or $trimmed.StartsWith('//')) {
      $out.Add($line)
      continue
    }
    # } else {  / } else if (...) {
    if ($line -match '^(\s*)\}\s*else(\s+if\s*\(.*\))?\s*\{\s*(//.*)?$') {
      $indent = $Matches[1]
      $elseIf = $Matches[2]
      $comment = $Matches[3]
      $out.Add("$indent}")
      if ($elseIf) {
        $out.Add("${indent}else$elseIf")
      } else {
        $out.Add("${indent}else")
      }
      $brace = "${indent}{"
      if ($comment) { $brace += " $comment" }
      $out.Add($brace)
      continue
    }
    # trailing { on same line as code
    if ($line -match '^(\s*)(.+?)\s*\{\s*(//.*)?$') {
      $indent = $Matches[1]
      $code = $Matches[2].TrimEnd()
      $comment = $Matches[3]
      if ($code -eq '{' -or $code -eq '}' -or $code.EndsWith('=') -or $code -match '=\s*$') {
        $out.Add($line)
        continue
      }
      # skip one-line lambdas / initializers already Allman-safe-ish if code contains only {
      $out.Add("$indent$code")
      $brace = "${indent}{"
      if ($comment) { $brace += " $comment" }
      $out.Add($brace)
      continue
    }
    $out.Add($line)
  }
  return ($out -join "`n")
}

foreach ($p in $Paths) {
  $files = @()
  if (Test-Path $p -PathType Container) {
    $files = Get-ChildItem -Path $p -Recurse -Include *.h,*.cpp,*.hpp,*.cc -File
  } elseif (Test-Path $p) {
    $files = @(Get-Item $p)
  }
  foreach ($f in $files) {
    $raw = [System.IO.File]::ReadAllText($f.FullName)
    $t = Convert-Indent4To2 $raw
    $t = Convert-Allman $t
    if (-not $t.EndsWith("`n")) { $t += "`n" }
    [System.IO.File]::WriteAllText($f.FullName, $t.Replace("`r`n","`n").Replace("`n","`r`n"), [System.Text.UTF8Encoding]::new($false))
    Write-Host "reformatted $($f.FullName)"
  }
}
