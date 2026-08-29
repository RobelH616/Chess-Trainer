import { Chess } from "chess.js"
import { api, type Puzzle, type PuzzleAttempt, type PuzzleStats } from "../api"
import { createBoard } from "../board"
import { chips, relativeTime } from "./shared"

export function render(root: HTMLElement): () => void {
  root.innerHTML = `<section><div class="page-heading"><div><p class="eyebrow">Puzzles</p><h1>Puzzles from your games</h1></div></div><div id="puzzle-stats" class="summary-strip"></div><div id="puzzle" class="puzzle-area"><p class="empty">Loading puzzle…</p></div></section>`
  const $ = <T extends HTMLElement>(selector: string) => root.querySelector<T>(selector)!
  let board: ReturnType<typeof createBoard> | undefined
  let puzzle: Puzzle | null = null
  let stats: PuzzleStats | undefined
  let started = 0
  let requested = Number(location.hash.split("/")[2]) // a specific puzzle, only for the first load
  const statsView = () => {
    if (stats)
      $("#puzzle-stats").innerHTML =
        `<span><strong>${stats.due}</strong> due now</span><span>${stats.total} cards</span><span>${stats.reviewed_today} reviewed · ${stats.correct_today} correct today</span>${stats.due === 0 && stats.next_due ? `<span>Next: ${relativeTime(stats.next_due)}</span>` : ""}`
  }
  const draw = () => {
    if (!puzzle) {
      $("#puzzle").innerHTML =
        `<div class="empty"><p>No puzzle is due right now.</p><p>Nice work. <a href="#/play">Play a game</a> and come back after it is analysed.</p></div>`
      return
    }
    $("#puzzle").innerHTML =
      `<div class="puzzle-layout"><div id="puzzle-board" class="board"></div><section class="panel"><div class="panel-title">Your turn</div><p>Find the best move.</p><button id="show-played">Show what I played</button><p id="played" hidden>You played <strong>${puzzle.your_move_san}</strong> in this position.</p><button id="hint">Hint</button><p id="hints" hidden>${chips(puzzle.motifs)}</p><div id="attempt-result"></div></section></div>`
    board?.destroy()
    board = createBoard($("#puzzle-board"))
    void board.setOrientation(puzzle.turn === "w" ? "white" : "black")
    void board.setPosition(puzzle.fen, false)
    started = performance.now()
    board.enableMoveInput((uci) => tryMove(uci))
    $("#show-played").onclick = () => {
      $("#played").hidden = false
    }
    $("#hint").onclick = () => {
      $("#hints").hidden = false
    }
  }
  // Synchronous legality check for the board; the server grades the attempt.
  const tryMove = (uci: string): boolean => {
    if (!puzzle || !board) return false
    try {
      const chess = new Chess(puzzle.fen)
      if (!chess.move({ from: uci.slice(0, 2), to: uci.slice(2, 4), promotion: uci[4] })) return false
    } catch {
      return false
    }
    board.disableMoveInput()
    void attempt(uci)
    return true
  }
  const attempt = async (uci: string) => {
    if (!puzzle || !board) return
    const result = await api.attemptPuzzle(puzzle.mistake_id, uci, Math.round(performance.now() - started))
    stats = result.stats
    statsView()
    board.arrows(
      uci === result.best
        ? [{ uci, type: "good" }]
        : [
            { uci, type: result.correct ? "good" : "critical" },
            { uci: result.best, type: "good" },
          ],
    )
    board.markers(result.motifs[0]?.squares ?? [])
    $("#attempt-result").innerHTML =
      `<div class="attempt ${result.correct ? "good" : "blunder"}"><strong>${result.correct ? "✓ Correct" : "✕ Not quite"}</strong><p>Your move: ${result.your_attempt_san}. Best: <strong>${result.best_san}</strong></p><p>${result.best_line_san.join(" ")}</p><p>Next due: ${relativeTime(result.next_due)}</p><button id="next-puzzle" class="primary">Next puzzle</button></div>`
    $("#next-puzzle").onclick = () => {
      requested = 0
      if (location.hash.startsWith("#/puzzles/")) history.replaceState(null, "", "#/puzzles")
      void load()
    }
  }
  const load = async () => {
    try {
      if (requested) {
        puzzle = await api.puzzle(requested)
        if (!stats) stats = (await api.nextPuzzle()).stats
      } else {
        const response = await api.nextPuzzle()
        puzzle = response.puzzle
        stats = response.stats
      }
      statsView()
      draw()
    } catch {
      $("#puzzle").innerHTML = `<p class="empty">Could not load a puzzle.</p>`
    }
  }
  void load()
  return () => board?.destroy()
}
