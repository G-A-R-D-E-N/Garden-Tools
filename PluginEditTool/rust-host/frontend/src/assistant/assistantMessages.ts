import type { Knowledge } from './knowledge';
import type { Hit } from './search';
import { OPEN_LESSON_EVENT } from '../tutorial/openLesson';

const EXCERPT_CHARS = 420;
export const STARTERS = ['assistant.starterEsl', 'assistant.starterClean', 'assistant.starterPrevis'] as const;

export interface LessonLink {
  id: string;
  title: string;
}

export interface Message {
  id: number;
  role: 'user' | 'bot';
  text: string;
  lessons?: LessonLink[];
  note?: string;
}

export function excerpt(text: string): string {
  const flat = text.trim();
  if (flat.length <= EXCERPT_CHARS) return flat;
  const cut = flat.slice(0, EXCERPT_CHARS);
  const stop = cut.lastIndexOf('. ');
  return `${(stop > EXCERPT_CHARS / 2 ? cut.slice(0, stop + 1) : cut).trim()}…`;
}

export function lessonLinks(hits: Hit[], knowledge: Knowledge): LessonLink[] {
  const seen = new Set<string>();
  const links: LessonLink[] = [];
  for (const { passage } of hits) {
    const lesson = passage.lessonId ? knowledge.lessons.get(passage.lessonId) : undefined;
    if (lesson && !seen.has(lesson.id)) {
      seen.add(lesson.id);
      links.push({ id: lesson.id, title: lesson.title });
    }
  }
  return links;
}

export function openLessonLink(link: LessonLink): void {
  window.dispatchEvent(new CustomEvent(OPEN_LESSON_EVENT, { detail: { id: link.id } }));
}
