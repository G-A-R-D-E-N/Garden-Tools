import { lessons, type Lesson } from '../tutorial/lessons';
import faqMarkdown from './faq.md?raw';
import { HELP_TOPICS } from './helpTopics';
import type { Passage } from './search';

export interface Knowledge {
  passages: Passage[];
  lessons: Map<string, Lesson>;
}

const MAX_PASSAGE_CHARS = 1800;

function splitSections(markdown: string, level: number): { heading: string; body: string }[] {
  const marker = new RegExp(`^#{1,${level}} +(.+)$`);
  const sections: { heading: string; body: string }[] = [];
  let current: { heading: string; lines: string[] } | null = null;
  let fenced = false;
  const flush = () => {
    if (current) sections.push({ heading: current.heading, body: current.lines.join('\n').trim() });
  };
  for (const line of markdown.split(/\r?\n/)) {
    if (line.startsWith('```')) fenced = !fenced;
    const match = fenced ? null : marker.exec(line);
    if (match) {
      flush();
      current = { heading: match[1].trim(), lines: [] };
    } else if (current) {
      current.lines.push(line);
    } else if (line.trim()) {
      current = { heading: '', lines: [line] };
    }
  }
  flush();
  return sections.filter(s => s.body || s.heading);
}

function clip(text: string): string {
  if (text.length <= MAX_PASSAGE_CHARS) return text;
  const cut = text.slice(0, MAX_PASSAGE_CHARS);
  const stop = Math.max(cut.lastIndexOf('. '), cut.lastIndexOf('\n'));
  return (stop > MAX_PASSAGE_CHARS / 2 ? cut.slice(0, stop + 1) : cut).trim();
}

export function buildKnowledge(source: readonly Lesson[]): Knowledge {
  const passages: Passage[] = [];
  for (const lesson of source) {
    for (const [i, section] of splitSections(lesson.body, 3).entries()) {
      const heading = section.heading && section.heading !== lesson.title ? `${lesson.title}: ${section.heading}` : lesson.title;
      passages.push({
        id: `lesson:${lesson.id}:${i}`, source: 'lesson', title: heading, text: clip(section.body), lessonId: lesson.id,
      });
    }
  }
  HELP_TOPICS.forEach((topic, i) => {
    passages.push({ id: `help:${i}`, source: 'help', title: topic.title, text: topic.text });
  });
  splitSections(faqMarkdown, 2).forEach((section, i) => {
    passages.push({ id: `faq:${i}`, source: 'faq', title: section.heading, text: clip(section.body) });
  });
  return { passages, lessons: new Map(source.map(l => [l.id, l])) };
}

let cached: Knowledge | null = null;

export function getKnowledge(): Knowledge {
  cached ??= buildKnowledge(lessons);
  return cached;
}
