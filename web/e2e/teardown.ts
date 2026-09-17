import { execSync } from "node:child_process"

// On Windows the venv's python.exe is a launcher that spawns the real
// interpreter; Playwright stops only the launcher. Stop the leftover test
// server, and only it: a process on our port whose command line is ours.
export default function teardown() {
  if (process.platform !== "win32") return
  const ps = [
    "Get-NetTCPConnection -LocalPort 18765 -State Listen -ErrorAction SilentlyContinue",
    "ForEach-Object { Get-CimInstance Win32_Process -Filter \\\"ProcessId=$($_.OwningProcess)\\\" }",
    "Where-Object { $_.CommandLine -match 'coach_server.app' }",
    "ForEach-Object { Stop-Process -Id $_.ProcessId -Force }",
  ].join(" | ")
  try {
    execSync(`powershell -NoProfile -Command "${ps}"`, { stdio: "ignore" })
  } catch {
    // nothing to stop
  }
}
