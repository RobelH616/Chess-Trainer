import { api, type Rate } from "../api"
import { lineChart, motifLabel, twoLineChart } from "./shared"

function rateRows(title: string, rows: ({ key?: string; motif?: string; games?: number } & Rate)[]) {
  const sorted = [...rows].sort((a, b) => (b.rate ?? -1) - (a.rate ?? -1))
  return `<section class="panel rate-section"><div class="panel-title">${title}<button class="table-toggle">Table view</button></div><div class="bar-view">${
    sorted
      .map((row) => {
        const rate = row.rate ?? 0
        const name = row.key ?? row.motif ?? "—"
        return `<div class="rate-row${row.reliable ? "" : " few"}"><span>${motifLabel(name)}</span><div class="bar-track"><i style="width:${rate * 100}%"></i><b style="left:${row.lo * 100}%;width:${Math.max(1, (row.hi - row.lo) * 100)}%"></b></div><small>${row.k} of ${row.n} · ${(rate * 100).toFixed(0)}%${row.games != null ? ` · ${row.games} games` : ""}${row.reliable ? "" : " · few samples"}</small></div>`
      })
      .join("") || `<p class="empty">No data yet.</p>`
  }</div><table hidden><thead><tr><th>Category</th><th>Rate</th><th>95% interval</th><th>Samples</th></tr></thead><tbody>${sorted.map((row) => `<tr><td>${motifLabel(row.key ?? row.motif ?? "")}</td><td>${((row.rate ?? 0) * 100).toFixed(0)}%</td><td>${(row.lo * 100).toFixed(0)}–${(row.hi * 100).toFixed(0)}%</td><td>${row.k} / ${row.n}</td></tr>`).join("")}</tbody></table></section>`
}

export function render(root: HTMLElement): () => void {
  root.innerHTML = `<section><div class="page-heading"><div><p class="eyebrow">Weaknesses</p><h1>Weaknesses</h1></div></div><div id="profile"><p class="empty">Loading profile…</p></div></section>`
  let cleanups: (() => void)[] = []
  const load = async () => {
    try {
      const profile = await api.profile()
      if (!profile.games_analysed) {
        root.querySelector("#profile")!.innerHTML =
          `<p class="empty">Play or import a few games to build your profile.</p>`
        return
      }
      const latest = profile.timeline.at(-1)
      root.querySelector("#profile")!.innerHTML =
        `<div class="tiles"><div><span>Games analysed</span><strong>${profile.games_analysed}</strong></div><div><span>Puzzle success</span><strong>${profile.puzzles.overall.rate == null ? "—" : `${(profile.puzzles.overall.rate * 100).toFixed(0)}%`}</strong><small>${(profile.puzzles.overall.lo * 100).toFixed(0)}–${(profile.puzzles.overall.hi * 100).toFixed(0)}% interval</small></div><div><span>Latest accuracy</span><strong>${latest ? `${latest.accuracy.toFixed(0)}%` : "—"}</strong></div></div>${rateRows("Tactics you miss", profile.motifs)}<section class="panel rate-section"><div class="panel-title">Why your mistakes happen <button class="table-toggle">Table view</button></div><div class="bar-view">${profile.mistake_tags.map((row) => `<div class="rate-row"><span>${motifLabel(row.tag)}</span><div class="bar-track"><i style="width:${Math.max(...profile.mistake_tags.map((item) => item.count), 1) ? (row.count / Math.max(...profile.mistake_tags.map((item) => item.count), 1)) * 100 : 0}%"></i></div><small>${row.count}</small></div>`).join("") || `<p class="empty">No data yet.</p>`}</div><table hidden><thead><tr><th>Tag</th><th>Count</th></tr></thead><tbody>${profile.mistake_tags.map((row) => `<tr><td>${motifLabel(row.tag)}</td><td>${row.count}</td></tr>`).join("")}</tbody></table></section>${rateRows("By phase", profile.phases)}${rateRows("By opening", profile.openings)}<section class="panel"><div class="panel-title">Progress over time</div><p>Accuracy</p><div id="accuracy-chart" class="chart"></div><p>Error rate</p><div id="error-chart" class="chart"></div></section>`
      root.querySelectorAll<HTMLButtonElement>(".table-toggle").forEach(
        (button) =>
          (button.onclick = () => {
            const section = button.closest("section")!
            const table = section.querySelector("table")!
            const bars = section.querySelector(".bar-view")!
            table.toggleAttribute("hidden")
            bars.toggleAttribute("hidden")
            button.textContent = table.hasAttribute("hidden") ? "Table view" : "Chart view"
          }),
      )
      if (profile.timeline.length) {
        const accuracy = profile.timeline.map((row) => row.accuracy / 100)
        const rolling = accuracy.map((_, index) => {
          const slice = accuracy.slice(Math.max(0, index - 4), index + 1)
          return slice.reduce((sum, value) => sum + value, 0) / slice.length
        })
        cleanups.push(
          twoLineChart(
            root.querySelector<HTMLElement>("#accuracy-chart")!,
            accuracy,
            rolling,
            "Accuracy",
            "5-game mean",
          ),
        )
        cleanups.push(
          lineChart(
            root.querySelector<HTMLElement>("#error-chart")!,
            profile.timeline.map((row) => row.error_rate),
            "Error rate",
          ),
        )
      }
    } catch {
      root.querySelector("#profile")!.innerHTML =
        `<p class="empty">Play or import a few games to build your profile.</p>`
    }
  }
  void load()
  return () => cleanups.forEach((cleanup) => cleanup())
}
