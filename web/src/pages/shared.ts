import uPlot from "uplot"
import "uplot/dist/uPlot.min.css"

// "missed_fork" -> "Missed fork". Free text (opening names) is shown unchanged.
export function motifLabel(tag: string) {
  if (!/^[a-z_]+$/.test(tag)) return tag
  const words = tag.replaceAll("_", " ")
  return words.charAt(0).toUpperCase() + words.slice(1)
}

export function chips(tags: string[]) {
  return tags.map((tag) => `<span class="chip">${motifLabel(tag)}</span>`).join("")
}

export function relativeTime(date: string) {
  const seconds = Math.max(0, new Date(date).getTime() - Date.now()) / 1000
  if (seconds < 3600) return `again in ${Math.max(1, Math.round(seconds / 60))} minutes`
  if (seconds < 86400) return `in ${Math.round(seconds / 3600)} hours`
  return `in ${Math.round(seconds / 86400)} days`
}

export function lineChart(
  element: HTMLElement,
  values: number[],
  label: string,
  onPick?: (index: number) => void,
  xLabel = "Game",
) {
  const data: uPlot.AlignedData = [values.map((_, index) => index + 1), values]
  const chart = new uPlot(
    {
      width: Math.max(240, element.clientWidth),
      height: 220,
      series: [{ label: xLabel }, { label, stroke: "#338ced", width: 2, points: { show: false } }],
      scales: { x: { time: false }, y: { range: [0, 1] } },
      axes: [
        {
          stroke: "#8b8987",
          grid: { stroke: "#3a3835" },
          incrs: [1, 2, 5, 10, 20, 50, 100],
          values: (_u, v) => v.map(String),
        },
        {
          stroke: "#8b8987",
          grid: { stroke: "#3a3835" },
          values: (_u, v) => v.map((x) => `${Math.round(x * 100)}%`),
        },
      ],
      cursor: { drag: { setScale: false } },
      hooks: {
        ready: [
          (u) => {
            if (!onPick) return
            u.over.style.cursor = "pointer"
            u.over.addEventListener("click", () => {
              if (u.cursor.idx != null) onPick(u.cursor.idx)
            })
          },
        ],
      },
    },
    data,
    element,
  )
  const observer = new ResizeObserver(() =>
    chart.setSize({ width: Math.max(240, element.clientWidth), height: 220 }),
  )
  observer.observe(element)
  return () => {
    observer.disconnect()
    chart.destroy()
  }
}

export function twoLineChart(
  element: HTMLElement,
  first: number[],
  second: number[],
  firstLabel: string,
  secondLabel: string,
) {
  const chart = new uPlot(
    {
      width: Math.max(240, element.clientWidth),
      height: 220,
      series: [
        { label: "Game" },
        { label: firstLabel, stroke: "#338ced", width: 2, points: { show: false } },
        { label: secondLabel, stroke: "#e76624", width: 2, points: { show: false } },
      ],
      scales: { x: { time: false }, y: { range: [0, 1] } },
      axes: [
        {
          stroke: "#8b8987",
          grid: { stroke: "#3a3835" },
          incrs: [1, 2, 5, 10, 20, 50, 100],
          values: (_u, v) => v.map(String),
        },
        {
          stroke: "#8b8987",
          grid: { stroke: "#3a3835" },
          values: (_u, v) => v.map((x) => `${Math.round(x * 100)}%`),
        },
      ],
    },
    [first.map((_, index) => index + 1), first, second],
    element,
  )
  const observer = new ResizeObserver(() =>
    chart.setSize({ width: Math.max(240, element.clientWidth), height: 220 }),
  )
  observer.observe(element)
  return () => {
    observer.disconnect()
    chart.destroy()
  }
}
