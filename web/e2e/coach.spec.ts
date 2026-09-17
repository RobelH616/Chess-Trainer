import { expect, test } from "@playwright/test"

// White to move; Qd4?? hangs the queen to the e5 pawn.
const START = "4k3/8/8/4p3/8/8/8/3QK3 w - - 0 1"
const sq = (s: string) => `rect[data-square=${s}]`

test("a blunder in a played game shows up in Review and Puzzles", async ({ page, request }) => {
  const game = await (
    await request.post("/api/games", { data: { colour: "white", movetime_ms: 200, start_fen: START, steer: false } })
  ).json()
  await page.addInitScript((id) => localStorage.setItem("chess-coach:last-game", String(id)), game.id)

  // Play: blunder the queen through the UI, wait for the engine to take it, resign.
  await page.goto("/#/play")
  await page.locator(sq("d1")).waitFor()
  await expect(page.locator("#connection")).toHaveText(/Your move/)
  await page.click(sq("d1"))
  await page.click(sq("d4"))
  await expect(page.locator(".move-row").first()).toContainText("exd4", { timeout: 20_000 })
  await page.click("#resign")
  await expect(page.locator("#game-over")).toContainText("0-1")

  // Review: analysis runs in the background; the page polls until it lands.
  await page.goto(`/#/review/${game.id}`)
  await expect(page.locator("#review-moves")).toContainText("Qd4??", { timeout: 60_000 })
  await page.getByText("Qd4??").click()
  const explanation = page.locator("#explanation")
  await expect(explanation).toContainText(/blunder/i)
  await expect(explanation).toContainText(/hanging piece/i)

  // Puzzles: the mistake became a card; repeating the blunder is graded wrong.
  await explanation.getByText("Practise this position").click()
  await expect(page.locator("#puzzle")).toContainText("Find the best move")
  await page.click(sq("d1"))
  await page.click(sq("d4"))
  await expect(page.locator("#attempt-result")).toContainText("Not quite", { timeout: 20_000 })
})
