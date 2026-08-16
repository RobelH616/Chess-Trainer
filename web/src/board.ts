import {
  Chessboard,
  COLOR,
  INPUT_EVENT_TYPE,
  type MoveEvent,
  type PromotionResult,
} from "cm-chessboard/src/Chessboard.js"
import { Markers, MARKER_TYPE } from "cm-chessboard/src/extensions/markers/Markers.js"
import { Arrows, ARROW_TYPE } from "cm-chessboard/src/extensions/arrows/Arrows.js"
import { PromotionDialog } from "cm-chessboard/src/extensions/promotion-dialog/PromotionDialog.js"

export type BoardController = {
  setPosition(fen: string, animated?: boolean): Promise<void>
  setOrientation(colour: "white" | "black"): Promise<void>
  highlight(squares: string[]): void
  arrow(uci?: string): void
  arrows(arrows: { uci: string; type?: "info" | "good" | "critical" }[]): void
  markers(squares: string[], type?: "square" | "dot"): void
  viewOnly(): void
  enableMoveInput(handler: (uci: string) => boolean): void
  disableMoveInput(): void
  destroy(): void
}

export function createBoard(element: HTMLElement): BoardController {
  const board = new Chessboard(element, {
    assetsUrl: "/cm-assets/",
    responsive: true,
    style: { cssClass: "default", showCoordinates: true, pieces: { file: "pieces/staunty.svg" } },
    extensions: [
      { class: Markers, props: { autoMarkers: null } },
      { class: Arrows },
      { class: PromotionDialog },
    ],
  })
  let input: ((uci: string) => boolean) | undefined
  let pendingPromotion: { from: string; to: string } | undefined
  const complete = (from: string, to: string, promotion = "") => input?.(`${from}${to}${promotion}`) ?? false
  board.enableMoveInput((event: MoveEvent) => {
    if (event.type === INPUT_EVENT_TYPE.moveInputStarted) return Boolean(input)
    if (event.type !== INPUT_EVENT_TYPE.validateMoveInput || !event.squareFrom || !event.squareTo) return true
    const from = event.squareFrom
    const to = event.squareTo
    const piece = board.getPiece?.(from)
    if (piece?.[1] === "p" && (to[1] === "1" || to[1] === "8")) {
      pendingPromotion = { from, to }
      board.showPromotionDialog?.(to, piece[0] as "w" | "b", (result: PromotionResult) => {
        if (result.type === "pieceSelected" && result.piece && pendingPromotion)
          complete(pendingPromotion.from, pendingPromotion.to, result.piece[1])
        pendingPromotion = undefined
      })
      return false
    }
    return complete(from, to)
  })
  return {
    setPosition: (fen, animated = true) => board.setPosition(fen, animated),
    setOrientation: (colour) => board.setOrientation(colour === "white" ? COLOR.white : COLOR.black, false),
    highlight: (squares) => {
      board.removeMarkers?.()
      squares.forEach((square) => board.addMarker?.(MARKER_TYPE.square, square))
    },
    arrow: (uci) => {
      board.removeArrows?.()
      if (uci && uci.length >= 4) board.addArrow?.(ARROW_TYPE.info, uci.slice(0, 2), uci.slice(2, 4))
    },
    arrows: (arrows) => {
      board.removeArrows?.()
      arrows.forEach(({ uci, type = "info" }) => {
        if (uci.length < 4) return
        const arrowType =
          type === "good" ? ARROW_TYPE.success : type === "critical" ? ARROW_TYPE.danger : ARROW_TYPE.info
        board.addArrow?.(arrowType, uci.slice(0, 2), uci.slice(2, 4))
      })
    },
    markers: (squares, type = "square") => {
      board.removeMarkers?.()
      squares.forEach((square) =>
        board.addMarker?.(type === "dot" ? MARKER_TYPE.dot : MARKER_TYPE.square, square),
      )
    },
    viewOnly: () => {
      input = undefined
    },
    enableMoveInput: (handler) => {
      input = handler
    },
    disableMoveInput: () => {
      input = undefined
    },
    destroy: () => board.destroy(),
  }
}
