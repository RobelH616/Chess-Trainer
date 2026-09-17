import { defineConfig } from "@playwright/test"
import { tmpdir } from "node:os"
import { join } from "node:path"

// Starts a backend on its own port with a throwaway database, serving web/dist
// (run `npm run build` first). Python comes from COACH_PYTHON or the project venv.
const isWin = process.platform === "win32"
const python = process.env.COACH_PYTHON ?? join("..", ".venv", isWin ? "Scripts/python.exe" : "bin/python")
const db = join(tmpdir(), `coach-e2e-${Date.now()}.db`)

export default defineConfig({
  testDir: "e2e",
  globalTeardown: "./e2e/teardown.ts",
  timeout: 120_000,
  use: { baseURL: "http://127.0.0.1:18765", viewport: { width: 1280, height: 900 } },
  webServer: {
    command: `"${python}" -m uvicorn coach_server.app:create_app --factory --port 18765`,
    cwd: "../server",
    url: "http://127.0.0.1:18765/api/health",
    env: { COACH_DB: db, COACH_ANALYSIS_DEPTH: "8" },
    reuseExistingServer: false,
    timeout: 60_000,
  },
})
