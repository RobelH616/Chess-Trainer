declare module "cm-chessboard/src/Chessboard.js" {
  export const COLOR: { white: string; black: string }
  export const INPUT_EVENT_TYPE: {
    moveInputStarted: string
    validateMoveInput: string
    moveInputFinished: string
  }
  export class Chessboard {
    constructor(element: HTMLElement, props: unknown)
    setPosition(fen: string, animated?: boolean): Promise<void>
    setOrientation(colour: string, animated?: boolean): Promise<void>
    getPiece(square: string): string | undefined
    enableMoveInput(callback: (event: MoveEvent) => boolean, colour?: string): void
    disableMoveInput(): void
    destroy(): void
    addMarker?: (type: unknown, square: string) => void
    removeMarkers?: () => void
    addArrow?: (type: unknown, from: string, to: string) => void
    removeArrows?: () => void
    showPromotionDialog?: (
      square: string,
      colour: "w" | "b",
      callback: (result: PromotionResult) => void,
    ) => void
  }
  export type MoveEvent = { type: string; squareFrom?: string; squareTo?: string; legalMove?: boolean }
  export type PromotionResult = { type: "pieceSelected" | "canceled"; piece?: string }
}
declare module "cm-chessboard/src/extensions/markers/Markers.js" {
  export class Markers {}
  export const MARKER_TYPE: Record<string, unknown>
}
declare module "cm-chessboard/src/extensions/arrows/Arrows.js" {
  export class Arrows {}
  export const ARROW_TYPE: Record<string, unknown>
}
declare module "cm-chessboard/src/extensions/promotion-dialog/PromotionDialog.js" {
  export class PromotionDialog {}
}
