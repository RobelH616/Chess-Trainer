export function renderPlaceholder(root: HTMLElement, title: string): () => void {
  root.innerHTML = `<section class="placeholder"><p class="eyebrow">Chess Coach</p><h1>${title}</h1><p>This page is coming soon.</p></section>`
  return () => {
    root.textContent = ""
  }
}
