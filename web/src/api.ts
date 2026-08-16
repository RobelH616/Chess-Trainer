export type Colour = "white" | "black"
export type GameState = {
  id: number
  colour: Colour
  start_fen: string
  fen: string
  moves: string[]
  sans: string[]
  turn: "w" | "b"
  human_to_move: boolean
  check: boolean
  status: "playing" | "finished"
  result: "1-0" | "0-1" | "1/2-1/2" | "*"
  termination: string | null
  legal: string[]
  movetime_ms: number
  pgn: string | null
  analysed: boolean
}
export type EngineInfo = {
  depth: number
  score: { cp: number | null; mate: number | null }
  pv: string[]
  pv_san: string[]
  nodes: number
  nps: number
}
export type GameSummary = {
  id: number
  played_at: string
  colour: Colour
  result: GameState["result"]
  status: GameState["status"]
  termination: string | null
  plies: number
  [key: string]: unknown
}
export type Motif = { tag: string; squares: string[] }
export type MoveRow = {
  id: number
  game_id: number
  ply: number
  fen_before: string
  played: string
  played_san: string
  best: string | null
  best_san: string | null
  cp_before: number
  cp_after: number
  wp_before: number
  wp_after: number
  class: "ok" | "inaccuracy" | "mistake" | "blunder"
  by_human: boolean
  phase: "opening" | "middlegame" | "endgame"
  mistake_id: number | null
  detail: {
    motifs: Motif[]
    best_line: string[]
    best_line_san: string[]
    refutation: string[]
    refutation_san: string[]
  } | null
  opportunities: { motif: string; taken: boolean }[]
}
export type Analysis = { game: GameState; moves: MoveRow[] }
export type Rate = { k: number; n: number; rate: number | null; lo: number; hi: number; reliable: boolean }
export type Puzzle = {
  mistake_id: number
  game_id: number
  ply: number
  fen: string
  turn: "w" | "b"
  class: string
  phase: string
  your_move: string
  your_move_san: string
  motifs: string[]
  due: string
  reps: number
  lapses: number
  played_at: string
}
export type PuzzleStats = {
  due: number
  total: number
  reviewed_today: number
  correct_today: number
  next_due: string | null
}
export type PuzzleAttempt = {
  correct: boolean
  your_attempt_san: string
  best: string
  best_san: string
  best_line_san: string[]
  original_mistake_san: string
  refutation_san: string[]
  next_due: string
  motifs: Motif[]
  stats: PuzzleStats
}
export type Profile = {
  games_analysed: number
  motifs: ({ motif: string } & Rate)[]
  mistake_tags: { tag: string; count: number }[]
  phases: ({ key: string; games: number; avg_wp_loss: number } & Rate)[]
  openings: ({ key: string; games: number; avg_wp_loss: number } & Rate)[]
  timeline: {
    game_id: number
    played_at: string
    moves: number
    errors: number
    blunders: number
    error_rate: number
    accuracy: number
  }[]
  puzzles: { overall: Rate; daily: { day: string; n: number; ok: number }[] }
}
export type SocketMessage =
  | { type: "state"; game: GameState }
  | { type: "thinking" }
  | ({ type: "info" } & EngineInfo)
  | { type: "error"; message: string }

async function request<T>(path: string, init?: RequestInit): Promise<T> {
  const response = await fetch(`/api${path}`, init)
  if (!response.ok) throw new Error(`Request failed (${response.status})`)
  return response.json() as Promise<T>
}
export const api = {
  createGame: (colour: Colour | "random", movetime_ms: number) =>
    request<GameState>("/games", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ colour, movetime_ms }),
    }),
  games: () => request<GameSummary[]>("/games"),
  game: (id: number) => request<GameState>(`/games/${id}`),
  resign: (id: number) => request<GameState>(`/games/${id}/resign`, { method: "POST" }),
  analysis: (id: number) => request<Analysis>(`/games/${id}/analysis`),
  analyse: (id: number) => request<Analysis>(`/games/${id}/analyse`, { method: "POST" }),
  importPgn: (pgn: string, player?: string) =>
    request<{ imported: number[] }>("/import", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ pgn, player, analyse: true }),
    }),
  nextPuzzle: () => request<{ puzzle: Puzzle | null; stats: PuzzleStats }>("/puzzles/next"),
  puzzle: (id: number) => request<Puzzle>(`/puzzles/${id}`),
  attemptPuzzle: (id: number, uci: string, time_ms: number) =>
    request<PuzzleAttempt>(`/puzzles/${id}/attempt`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ uci, time_ms }),
    }),
  profile: () => request<Profile>("/profile"),
}
export function gameSocket(id: number): WebSocket {
  const protocol = location.protocol === "https:" ? "wss:" : "ws:"
  return new WebSocket(`${protocol}//${location.host}/ws/games/${id}`)
}
