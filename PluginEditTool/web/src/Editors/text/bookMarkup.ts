export type BookAlign = 'left' | 'center' | 'right' | 'justify';
export type BookTag = 'p' | 'div' | 'b' | 'i' | 'u' | 'font' | 'ul' | 'li';

export type BookNode =
  | { kind: 'text'; text: string }
  | { kind: 'break' }
  | { kind: 'page' }
  | { kind: 'image'; src: string; width?: number; height?: number }
  | { kind: 'element'; tag: BookTag; align?: BookAlign; size?: number; color?: string; font?: BookFont; children: BookNode[] };

export type BookFont = 'handwritten' | 'mono';

export interface BookDocument { nodes: BookNode[]; unknownTags: string[] }

const CONTAINERS = new Set<string>(['p', 'div', 'b', 'i', 'u', 'font', 'ul', 'li']);
const ALIGNS = new Set<string>(['left', 'center', 'right', 'justify']);
const TOKEN = /<\s*(\/?)\s*([a-zA-Z][a-zA-Z0-9]*)([^>]*)>|\[pagebreak\]/gi;
const ATTRIBUTE = /([a-zA-Z-]+)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+))/g;
const ENTITIES: Record<string, string> = { lt: '<', gt: '>', amp: '&', quot: '"', apos: "'", nbsp: ' ' };

export const decodeEntities = (text: string) =>
  text.replace(/&(lt|gt|amp|quot|apos|nbsp);/g, (_, name: string) => ENTITIES[name]);

function attributes(raw: string): Map<string, string> {
  const found = new Map<string, string>();
  for (const hit of raw.matchAll(ATTRIBUTE)) found.set(hit[1].toLowerCase(), decodeEntities(hit[2] ?? hit[3] ?? hit[4] ?? ''));
  return found;
}

const bounded = (value: string | undefined, min: number, max: number): number | undefined => {
  const n = Number.parseInt(value ?? '', 10);
  return Number.isFinite(n) ? Math.min(max, Math.max(min, n)) : undefined;
};

function fontOf(face: string | undefined): BookFont | undefined {
  if (!face) return undefined;
  if (/handwrit/i.test(face)) return 'handwritten';
  if (/terminal|console|mono/i.test(face)) return 'mono';
  return undefined;
}

function element(tag: BookTag, attrs: Map<string, string>): BookNode & { kind: 'element' } {
  const align = attrs.get('align')?.toLowerCase();
  const color = attrs.get('color');
  return {
    kind: 'element', tag, children: [],
    align: align && ALIGNS.has(align) ? align as BookAlign : undefined,
    size: tag === 'font' ? bounded(attrs.get('size'), 6, 72) : undefined,
    color: color && /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.test(color) ? color : undefined,
    font: tag === 'font' ? fontOf(attrs.get('face')) : undefined,
  };
}

export function parseBookText(source: string): BookDocument {
  const root: BookNode[] = [];
  const stack: (BookNode & { kind: 'element' })[] = [];
  const unknown = new Set<string>();
  const sink = () => (stack.length > 0 ? stack[stack.length - 1].children : root);
  const pushText = (text: string) => { if (text) sink().push({ kind: 'text', text: decodeEntities(text) }); };
  let at = 0;
  for (const hit of source.matchAll(TOKEN)) {
    const start = hit.index ?? 0;
    pushText(source.slice(at, start));
    at = start + hit[0].length;
    if (hit[2] === undefined) { sink().push({ kind: 'page' }); continue; }
    const tag = hit[2].toLowerCase();
    const closing = hit[1] === '/';
    if (tag === 'br') { if (!closing) sink().push({ kind: 'break' }); continue; }
    if (tag === 'img') {
      const attrs = attributes(hit[3]);
      if (!closing) sink().push({ kind: 'image', src: attrs.get('src') ?? '', width: bounded(attrs.get('width'), 1, 1024), height: bounded(attrs.get('height'), 1, 1024) });
      continue;
    }
    if (!CONTAINERS.has(tag)) { unknown.add(tag); continue; }
    if (!closing) {
      const opened = element(tag as BookTag, attributes(hit[3]));
      sink().push(opened);
      stack.push(opened);
      continue;
    }
    const open = stack.map(node => node.tag).lastIndexOf(tag as BookTag);
    if (open >= 0) stack.length = open;
  }
  pushText(source.slice(at));
  return { nodes: root, unknownTags: [...unknown].sort() };
}
