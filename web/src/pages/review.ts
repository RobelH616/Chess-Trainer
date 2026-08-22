import { api, type Analysis, type MoveRow } from "../api"
import { createBoard } from "../board"
import { chips, lineChart } from "./shared"

// Only the player's own moves are judged in the move list.
const symbol = (row: MoveRow) =>
  !row.by_human
    ? ""
    : row.class === "inaccuracy"
      ? "?!"
      : row.class === "mistake"
        ? "?"
        : row.class === "blunder"
          ? "??"
          : ""
const status = (row: MoveRow) => (row.class === "ok" || !row.by_human ? "" : ` ${row.class}`)

export function render(root: HTMLElement): () => void {
  root.innerHTML = `<section class="review-page"><div class="page-heading"><div><p class="eyebrow">Review</p><h1>Game review</h1></div><button id="reanalyze">Re-analyse</button></div><div class="review-layout"><aside><section class="panel"><div class="panel-title">Finished games</div><div id="games" class="game-list"></div></section><section class="panel import"><div class="panel-title">Import PGN</div><textarea id="pgn" placeholder="Paste PGN here"></textarea><input id="player" placeholder="Your name (optional)"><button id="import" class="primary">Import</button><p id="import-status"></p></section></aside><div id="review-content" class="review-content"><p class="empty">Choose a finished game to review.</p></div></div></section>`
  const $ = <T extends HTMLElement>(selector: string) => root.querySelector<T>(selector)!
  let selected = Number(location.hash.split("/")[2]) || 0
  let board: ReturnType<typeof createBoard> | undefined
  let analysis: Analysis | undefined
  let ply = 0
  let graphCleanup: (() => void) | undefined
  let timer: number | undefined
  const showError = (message: string) => {
    $("#review-content").innerHTML = `<p class="empty">${message}</p>`
  }
  const renderAnalysis = () => {
    if (!analysis) return
    const { game, moves } = analysis
    const playerMoves = moves.filter((move) => move.by_human)
    const counts = ["inaccuracy", "mistake", "blunder"].map(
      (kind) => playerMoves.filter((move) => move.class === kind).length,
    )
    const loss =
      playerMoves.reduce((total, move) => total + Math.max(0, move.wp_before - move.wp_after), 0) /
      Math.max(1, playerMoves.length)
    $("#review-content").innerHTML =
      `<div class="summary-strip"><span>${counts[0]} inaccurac${counts[0] === 1 ? "y" : "ies"}</span><span>${counts[1]} mistake${counts[1] === 1 ? "" : "s"}</span><span>${counts[2]} blunder${counts[2] === 1 ? "" : "s"}</span><strong>${Math.max(0, 100 * (1 - 4 * loss)).toFixed(0)}% accuracy</strong></div><div class="review-main"><div><div id="review-board" class="board"></div><div class="nav-controls"><button data-nav="0">First</button><button data-nav="-1">Prev</button><span id="ply-label"></span><button data-nav="1">Next</button><button data-nav="last">Last</button></div></div><aside class="panel"><div class="panel-title">Moves</div><div id="review-moves" class="review-moves"></div></aside></div><section class="panel"><div class="panel-title">Evaluation · White win probability</div><div id="eval-chart" class="chart"></div></section><section id="explanation" class="panel"></section>`
    board?.destroy()
    board = createBoard($("#review-board"))
    board.setOrientation(game.colour)
    board.viewOnly()
    root.querySelectorAll<HTMLButtonElement>("[data-nav]").forEach(
      (button) =>
        (button.onclick = () => {
          const value = button.dataset.nav!
          ply =
            value === "0"
              ? 0
              : value === "last"
                ? moves.length
                : Math.max(0, Math.min(moves.length, ply + Number(value)))
          updatePly()
        }),
    )
    graphCleanup?.()
    graphCleanup = lineChart(
      $("#eval-chart"),
      moves.map((move) => (move.fen_before.split(" ")[1] === "b" ? 1 - move.wp_after : move.wp_after)),
      "White win probability",
      (index) => {
        ply = index + 1
        updatePly()
      },
      "Ply",
    )
    updatePly()
  }
  const updatePly = () => {
    if (!analysis || !board) return
    const moves = analysis.moves
    const row = ply > 0 ? moves[ply - 1] : undefined
    const fen =
      row && row.by_human && row.class !== "ok"
        ? row.fen_before
        : row
          ? (moves[ply]?.fen_before ?? analysis.game.fen)
          : analysis.game.start_fen
    void board.setPosition(fen, false)
    if (row?.by_human && row.class !== "ok") {
      board.arrows([
        { uci: row.played, type: "critical" },
        ...(row.best ? [{ uci: row.best, type: "good" as const }] : []),
      ])
      board.markers(row.detail?.motifs[0]?.squares ?? [])
    } else {
      board.arrows([])
      board.markers([])
    }
    $("#ply-label").textContent = `Ply ${ply} / ${moves.length}`
    const list = $("#review-moves")
    list.innerHTML = ""
    moves.forEach((move, index) => {
      const button = document.createElement("button")
      button.className = `move-button${status(move)}${index + 1 === ply ? " current" : ""}`
      button.textContent = `${Math.floor(index / 2) + 1}${index % 2 ? "…" : "."} ${move.played_san}${symbol(move)}`
      button.onclick = () => {
        ply = index + 1
        updatePly()
      }
      list.append(button)
    })
    const panel = $("#explanation")
    if (row?.by_human && row.class !== "ok") {
      const detail = row.detail
      panel.innerHTML = `<div class="panel-title ${row.class}">${row.class} ${symbol(row)}</div><p>You played <strong>${row.played_san}</strong>, better was <strong>${row.best_san ?? "—"}</strong>${detail?.best_line_san.length ? ` (best line: ${detail.best_line_san.join(" ")})` : ""}.</p><p>Refutation: ${detail?.refutation_san.join(" ") || "Not available"}</p><p>${chips(detail?.motifs.map((motif) => motif.tag) ?? [])}</p><p>Win probability lost: <strong>−${Math.round(100 * Math.max(0, row.wp_before - row.wp_after))}%</strong></p>${row.mistake_id ? `<a class="button-link" href="#/puzzles/${row.mistake_id}">Practise this position</a>` : ""}`
    } else
      panel.innerHTML = `<div class="panel-title">Position</div><p>Select one of your marked moves to see an explanation.</p>`
  }
  const loadAnalysis = async (id: number) => {
    selected = id
    try {
      analysis = await api.analysis(id)
      ply = 0
      renderAnalysis()
      if (analysis.game.status === "finished" && !analysis.game.analysed)
        timer = window.setTimeout(() => void loadAnalysis(id), 2000)
    } catch {
      showError("Could not load that game.")
    }
  }
  const loadGames = async () => {
    try {
      const games = await api.games()
      const list = $("#games")
      list.innerHTML = ""
      games
        .filter((game) => game.status === "finished")
        .forEach((game) => {
          const button = document.createElement("button")
          button.className = `game-item${game.id === selected ? " current" : ""}`
          button.innerHTML = `<strong>${new Date(game.played_at).toLocaleDateString()} · ${game.colour}</strong><span>${game.result} · ${String(game.opening_name ?? "Unclassified")}</span>${!game.analysed ? "<em>analysing…</em>" : ""}`
          button.onclick = () => {
            location.hash = `#/review/${game.id}`
          }
          list.append(button)
        })
      if (selected) void loadAnalysis(selected)
    } catch {
      $("#games").textContent = "Could not load games."
    }
  }
  $("#import").onclick = async () => {
    try {
      const result = await api.importPgn(
        $<HTMLTextAreaElement>("#pgn").value,
        $<HTMLInputElement>("#player").value || undefined,
      )
      $("#import-status").textContent = `Imported ${result.imported.length} game(s).`
      await loadGames()
    } catch {
      $("#import-status").textContent = "Import failed."
    }
  }
  $("#reanalyze").onclick = async () => {
    if (selected) {
      $("#reanalyze").textContent = "Analysing…"
      analysis = await api.analyse(selected)
      renderAnalysis()
      $("#reanalyze").textContent = "Re-analyse"
    }
  }
  const keys = (event: KeyboardEvent) => {
    if (event.key === "ArrowLeft") {
      ply = Math.max(0, ply - 1)
      updatePly()
    }
    if (event.key === "ArrowRight") {
      ply = Math.min(analysis?.moves.length ?? 0, ply + 1)
      updatePly()
    }
  }
  addEventListener("keydown", keys)
  void loadGames()
  return () => {
    removeEventListener("keydown", keys)
    if (timer) clearTimeout(timer)
    graphCleanup?.()
    board?.destroy()
  }
}
