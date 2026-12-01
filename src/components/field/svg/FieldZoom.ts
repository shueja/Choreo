import * as d3 from "d3";

interface CenterDetail {
  x: number;
  y: number;
  k: number;
}

export function waypointZoom(
  points: { x: number; y: number }[]
): CenterDetail | null {
  if (points.length === 0) {
    return null;
  }
  let xMin = Infinity;
  let xMax = -Infinity;
  let yMin = Infinity;
  let yMax = -Infinity;
  for (const point of points) {
    xMin = Math.min(xMin, point.x);
    xMax = Math.max(xMax, point.x);
    yMin = Math.min(yMin, point.y);
    yMax = Math.max(yMax, point.y);
  }
  return {
    x: (xMin + xMax) / 2,
    y: (yMin + yMax) / 2,
    k: Math.min(10 / (xMax - xMin) + 0.01, 1.7)
  };
}

export function attachFieldZoom(
  svg: SVGSVGElement,
  onZoom: (transform: d3.ZoomTransform) => void
): () => void {
  const behavior = d3
    .zoom<SVGSVGElement, undefined>()
    .scaleExtent([0.3, 12])
    .on("zoom", (event) => onZoom(event.transform));
  const selection = d3.select<SVGSVGElement, undefined>(svg);
  const transition = () => d3.transition().duration(750).ease(d3.easeCubicOut);
  const center = (event: Event) => {
    const { x, y, k } = (event as CustomEvent<CenterDetail>).detail;
    selection.call(behavior.scaleTo, k);
    selection.transition(transition()).call(behavior.translateTo, x, -y);
  };
  const zoomIn = () =>
    selection.transition(transition()).call(behavior.scaleBy, 2);
  const zoomOut = () =>
    selection.transition(transition()).call(behavior.scaleBy, 0.5);

  selection.call(behavior).on("dblclick.zoom", null);
  window.addEventListener("center", center);
  window.addEventListener("zoomIn", zoomIn);
  window.addEventListener("zoomOut", zoomOut);

  return () => {
    selection.interrupt();
    selection.on(".zoom", null);
    window.removeEventListener("center", center);
    window.removeEventListener("zoomIn", zoomIn);
    window.removeEventListener("zoomOut", zoomOut);
  };
}
