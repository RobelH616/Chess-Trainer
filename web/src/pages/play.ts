import { Chess } from "chess.js"
import { api, gameSocket, type Colour, type EngineInfo, type GameState, type SocketMessage } from "../api"
import { createBoard, type BoardController } from "../board"

const LAST_GAME = "chess-coach:last-game"
const times = [
  [200, "0.2s"],
  [500, "0.5s"],
  [1000, "1s"],
  [2000, "2s"],
  [5000, "5s"],
] as const

function fmtScore(info?: EngineInfo) {
  if (!info) return "—"
  if (info.score.mate !== null) return `M${info.score.mate > 0 ? "+" : ""}${info.score.mate}`
  return `${(info.score.cp ?? 0) >= 0 ? "+" : ""}${((info.score.cp ?? 0) / 100).toFixed(2)}`
}
function evalFraction(info?: EngineInfo) {
  if (!info) return 0.5
  if (info.score.mate !== null) return info.score.mate > 0 ? 1 : 0
  return 1 / (1 + Math.pow(10, -(info.score.cp ?? 0) / 400))
}
function formatNumber(n: number) {
  return new Intl.NumberFormat(undefined, { notation: "compact", maximumFractionDigits: 1 }).format(n)
}
function kingSquare(fen: string, colour: "w" | "b") {
  const chess = new Chess(fen)
  return chess
    .board()
    .flat()
    .find((p) => p?.type === "k" && p.color === colour)?.square
}

export function render(root: HTMLElement): () => void {
  root.innerHTML = `<section class="play-page">
    <div class="game-layout">
      <div class="board-col">
        <div class="player-bar"><span class="avatar engine-avatar"></span><span class="player-name" id="top-name">Engine</span><span class="player-meta" id="thinking"></span></div>
        <div class="board-area">
          <div class="eval"><div class="eval-track"><div id="eval-fill"></div></div><span id="eval-label">0.0</span></div>
          <div id="board" class="board"></div>
        </div>
        <div class="player-bar"><span class="avatar you-avatar"></span><span class="player-name" id="bottom-name">You</span></div>
      </div>
      <aside class="side-panel">
        <section class="panel play-controls">
          <div class="control-row">
            <select id="colour" aria-label="Colour"><option value="white">Play as White</option><option value="black">Play as Black</option><option value="random">Random colour</option></select>
            <select id="time" aria-label="Engine think time">${times.map(([ms, label]) => `<option value="${ms}"${ms === 1000 ? " selected" : ""}>${label} / move</option>`).join("")}</select>
          </div>
          <button id="new-game" class="primary">New game</button>
          <div class="control-row"><button id="resign" disabled>Resign</button><button id="copy-pgn" hidden>Copy PGN</button><button id="reconnect" hidden>Reconnect</button></div>
          <div id="game-over"></div>
          <p id="connection" class="connection">Preparing game…</p>
        </section>
        <section class="panel moves"><div id="move-list" class="move-list"></div></section>
        <section class="panel engine">
          <div class="engine-score"><strong id="score">—</strong><span id="depth">Depth —</span><span class="engine-stats"><span id="nodes">—</span> nodes · <span id="nps">—</span>/s</span></div>
          <p id="pv" class="pv">Waiting for a position…</p>
        </section>
      </aside>
    </div></section>`
  const $ = <T extends HTMLElement>(selector: string) => root.querySelector<T>(selector)!
  const board: BoardController = createBoard($("#board"))
  let socket: WebSocket | undefined
  let state: GameState | undefined
  let info: EngineInfo | undefined
  let disconnected = false
  const setConnection = (text: string, bad = false) => {
    const el = $("#connection")
    el.textContent = text
    el.classList.toggle("bad", bad)
  }
  const send = (data: object) => {
    if (socket?.readyState === WebSocket.OPEN) socket.send(JSON.stringify(data))
    else setConnection("Not connected — reconnect to continue", true)
  }
  const updateInfo = () => {
    $("#score").textContent = fmtScore(info)
    $("#eval-label").textContent = fmtScore(info)
    $("#depth").textContent = info ? `Depth ${info.depth}` : "Depth —"
    $("#nodes").textContent = info ? formatNumber(info.nodes) : "—"
    $("#nps").textContent = info ? formatNumber(info.nps) : "—"
    $("#pv").textContent = info?.pv_san.join(" ") || "Waiting for a position…"
    const fraction = evalFraction(info)
    // White's share is always the light fill; playing Black flips the bar so it hangs from the top.
    $(".eval").classList.toggle("flipped", state?.colour === "black")
    $("#eval-fill").style.height = `${fraction * 100}%`
  }
  const updateMoves = () => {
    if (!state) return
    const list = $("#move-list")
    list.innerHTML = ""
    for (let i = 0; i < state.sans.length; i += 2) {
      const row = document.createElement("div")
      row.className = "move-row"
      const last = state.sans.length - 1
      const cell = (j: number) => `<b class="${j === last ? "current" : ""}">${state!.sans[j] ?? ""}</b>`
      row.innerHTML = `<span>${Math.floor(i / 2) + 1}.</span>${cell(i)}${cell(i + 1)}`
      list.append(row)
    }
    list.scrollTop = list.scrollHeight
  }
  const updateState = (next: GameState) => {
    $("#top-name").textContent = `Engine (${next.colour === "white" ? "Black" : "White"})`
    $("#bottom-name").textContent = `You (${next.colour === "white" ? "White" : "Black"})`
    state = next
    $("#thinking").textContent = ""
    board.setOrientation(next.colour)
    board.setPosition(next.fen)
    const last = next.moves.at(-1)
    const marks = last ? [last.slice(0, 2), last.slice(2, 4)] : []
    if (next.check) {
      const king = kingSquare(next.fen, next.turn)
      if (king) marks.push(king)
    }
    board.highlight(marks)
    board.arrow()
    updateInfo()
    updateMoves()
    const playing = next.status === "playing"
    $("#resign").toggleAttribute("disabled", !playing)
    $("#copy-pgn").hidden = !(next.status === "finished" && next.pgn)
    const banner = $("#game-over")
    banner.innerHTML =
      next.status === "finished"
        ? `<div class="game-over"><strong>${next.result}</strong><span>${next.termination ?? "Game finished"}</span></div>`
        : ""
    if (playing) localStorage.setItem(LAST_GAME, String(next.id))
    else localStorage.removeItem(LAST_GAME)
    if (next.human_to_move && playing) {
      board.enableMoveInput((uci) => tryMove(uci))
    } else board.disableMoveInput()
  }
  const tryMove = (uci: string) => {
    if (!state || !state.human_to_move || !state.legal.includes(uci)) return false
    try {
      const chess = new Chess(state.fen)
      const move = chess.move({ from: uci.slice(0, 2), to: uci.slice(2, 4), promotion: uci[4] })
      if (!move) return false
      board.setPosition(chess.fen())
      board.disableMoveInput()
      send({ type: "move", uci })
      return true
    } catch {
      return false
    }
  }
  const connect = (id: number) => {
    socket?.close()
    disconnected = false
    $("#reconnect").hidden = true
    setConnection("Connecting…")
    const ws = (socket = gameSocket(id))
    ws.onopen = () => {
      if (socket === ws) setConnection("Connected")
    }
    ws.onmessage = ({ data }) => {
      if (socket !== ws) return
      const message = JSON.parse(data) as SocketMessage
      if (message.type === "state") {
        updateState(message.game)
        setConnection(message.game.human_to_move ? "Your move" : "Engine's move")
      } else if (message.type === "thinking") {
        $("#thinking").textContent = "thinking…"
        setConnection("Engine thinking…")
      } else if (message.type === "info") {
        info = message
        $("#thinking").textContent = "thinking…"
        board.arrow(message.pv[0])
        updateInfo()
      } else if (message.type === "error") setConnection(message.message, true)
    }
    ws.onerror = () => {
      if (socket === ws) setConnection("Connection error", true)
    }
    ws.onclose = () => {
      if (socket === ws && !disconnected) {
        disconnected = true
        setConnection("Disconnected", true)
        $("#reconnect").hidden = false
      }
    }
  }
  const newGame = async () => {
    info = undefined
    try {
      setConnection("Starting game…")
      const colour = $("#colour") as HTMLSelectElement
      const time = $("#time") as HTMLSelectElement
      const game = await api.createGame(colour.value as Colour | "random", Number(time.value))
      updateState(game)
      connect(game.id)
    } catch (error) {
      setConnection(error instanceof Error ? error.message : "Could not start game", true)
    }
  }
  $("#new-game").onclick = () => void newGame()
  $("#resign").onclick = () => {
    if (state) send({ type: "resign" })
  }
  $("#reconnect").onclick = () => {
    if (state) connect(state.id)
  }
  $("#copy-pgn").onclick = async () => {
    if (state?.pgn) {
      await navigator.clipboard.writeText(state.pgn)
      $("#copy-pgn").textContent = "Copied!"
    }
  }
  const saved = Number(localStorage.getItem(LAST_GAME))
  if (Number.isInteger(saved) && saved > 0) connect(saved)
  else void newGame()
  return () => {
    disconnected = true
    socket?.close()
    board.destroy()
  }
}
