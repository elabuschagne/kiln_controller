# Daily kiln evaluation: runs Claude unattended with only the tools the job needs.
# Scheduled by the Windows task "Kiln daily evaluation"; output goes to tuning\runs\<date>.log.
Set-Location (Split-Path $PSScriptRoot -Parent)
New-Item -ItemType Directory -Force "tuning\runs" | Out-Null
$log = "tuning\runs\$(Get-Date -Format yyyy-MM-dd).log"
$tools = @(
  "Read",
  "Edit(tuning/days.jsonl)",
  "Bash(python tuning/analyze.py)",
  "Bash(python tuning/apply.py:*)",
  "mcp__claude_ai_Claude_Docs__guide",
  "mcp__claude_ai_Claude_Docs__read",
  "mcp__claude_ai_Claude_Docs__query",
  "mcp__claude_ai_Claude_Docs__update",
  "mcp__claude_ai_Claude_Docs__batch"
)
$prompt = "Do today's daily kiln evaluation exactly as tuning/daily_eval.md says. Read that file first, then follow it step by step."
"=== $(Get-Date -Format s) start" | Out-File $log -Append -Encoding utf8
& "$env:USERPROFILE\.local\bin\claude.exe" -p $prompt --allowedTools $tools 2>&1 | Out-File $log -Append -Encoding utf8
"=== $(Get-Date -Format s) end, exit $LASTEXITCODE" | Out-File $log -Append -Encoding utf8
