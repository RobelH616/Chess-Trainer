import "./style.css"
import { render as play } from "./pages/play"
import { render as review } from "./pages/review"
import { render as puzzles } from "./pages/puzzles"
import { render as weaknesses } from "./pages/weaknesses"

const app = document.querySelector<HTMLElement>("#app")!
const routes: Record<string, (root: HTMLElement) => () => void> = {
  "/play": play,
  "/review": review,
  "/puzzles": puzzles,
  "/weaknesses": weaknesses,
}
let cleanup: (() => void) | undefined
function route() {
  cleanup?.()
  const path = location.hash.slice(1) || "/play"
  const render =
    routes[path] ??
    (path.startsWith("/review/") ? review : path.startsWith("/puzzles/") ? puzzles : routes["/play"])
  const current = location.hash.slice(1) || "/play"
  const labels: Record<string, string> = {
    "/play": "Play",
    "/review": "Review",
    "/puzzles": "Puzzles",
    "/weaknesses": "Weaknesses",
  }
  const links = Object.keys(routes)
    .map((p) => `<a class="${current.startsWith(p) ? "active" : ""}" href="#${p}">${labels[p]}</a>`)
    .join("")
  app.innerHTML = `<aside class="sidebar"><a class="brand" href="#/play">Chess Coach</a><nav>${links}</nav></aside><main id="page"></main>`
  cleanup = render(app.querySelector<HTMLElement>("#page")!)
}
addEventListener("hashchange", route)
route()
