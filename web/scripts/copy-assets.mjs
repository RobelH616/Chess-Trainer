import { cp, mkdir } from "node:fs/promises"

await mkdir("public", { recursive: true })
await cp("node_modules/cm-chessboard/assets", "public/cm-assets", { recursive: true, force: true })
