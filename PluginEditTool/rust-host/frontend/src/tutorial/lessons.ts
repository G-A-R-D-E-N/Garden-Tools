export interface Lesson {
  id: string;
  title: string;
  summary: string;
  body: string;
}

const FILE_NAME = /(?:^|\/)(\d+)-[^/]+\.md$/;

export function parseLesson(path: string, raw: string): (Lesson & { order: number }) | null {
  const name = FILE_NAME.exec(path);
  if (!name) return null;
  const lines = raw.split(/\r?\n/);
  if (lines[0]?.trim() !== '---') return null;
  const end = lines.indexOf('---', 1);
  if (end < 0) return null;
  const meta: Record<string, string> = {};
  for (const line of lines.slice(1, end)) {
    const colon = line.indexOf(':');
    if (colon > 0) meta[line.slice(0, colon).trim()] = line.slice(colon + 1).trim();
  }
  const { id, title, summary } = meta;
  if (!id || !title || !summary) return null;
  return { id, title, summary, body: lines.slice(end + 1).join('\n').trim(), order: Number(name[1]) };
}

const files = import.meta.glob('./lessons/*.md', { query: '?raw', import: 'default', eager: true }) as Record<string, string>;

export function loadLessons(source: Record<string, string>): Lesson[] {
  return Object.entries(source)
    .map(([path, raw]) => parseLesson(path, raw))
    .filter((l): l is Lesson & { order: number } => l !== null)
    .sort((a, b) => a.order - b.order)
    .map(({ id, title, summary, body }) => ({ id, title, summary, body }));
}

export const lessons: Lesson[] = loadLessons(files);

export function getLesson(id: string): Lesson | undefined {
  return lessons.find(l => l.id === id);
}
