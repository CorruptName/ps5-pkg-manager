export interface Rect { x: number; y: number; width: number; height: number }
export interface GeometrySection { type: string; summary?: string; layout: {width: string; height: string; columns: number} }
export interface Geometry {width: number; height: number; title: Rect; cards: Array<{index: number; image: Rect; caption: Rect}>;
  buttons: Array<Rect & {role: string; label: string}>; image: Rect | null; headline: Rect | null; summary: Rect | null;
  titleFont: number; headlineFont: number; textFont: number}
export function v2PanelWidth(width: string): number;
export function v2PanelX(start: number): number;
export function v2FitArtwork(box: Rect, ratio: number): Rect;
export function v2Text(value: string, box: Rect, fontSize: number): string;
export function v2Geometry(section: GeometrySection, itemCount: number): Geometry;
export interface OriginalSlot extends Rect {
  kind: 'title' | 'name' | 'summary' | 'art' | 'button' | 'caption';
  index: number; preview?: number; variant?: string;
  focus?: boolean; label?: string; browse?: boolean;
}
export interface OriginalScene {height: number; slots: OriginalSlot[]}
export function originalScene(section: GeometrySection & {id: string}, count: number, packageCount?: number): OriginalScene | null;
export function originalArtUrl(url: string, variant?: string): string;
export function originalLandingItems<T extends {id:string}>(items:T[],catalog?:T[]): (T & {platformBadge:string;editions:T[] | null})[];
export function originalBadge(slot: OriginalSlot,mark?:string): Rect | null;
