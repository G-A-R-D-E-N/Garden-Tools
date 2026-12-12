import { describe, expect, it } from 'vitest';
import { getLesson, lessons, loadLessons, parseLesson } from './lessons';
import { SHOW_ME_PREFIX, SHOW_ME_TARGETS, showMeStep } from './showMe';

const doc = (id: string, title = 'T', summary = 'S') => `---\nid: ${id}\ntitle: ${title}\nsummary: ${summary}\n---\n\nBody ${id}`;

describe('parseLesson', () => {
  it('reads frontmatter and body', () => {
    expect(parseLesson('./lessons/01-a.md', doc('a', 'Title', 'Sum'))).toEqual({ id: 'a', title: 'Title', summary: 'Sum', body: 'Body a', order: 1 });
  });

  it('splits on the first colon only, so titles may hold colons', () => {
    expect(parseLesson('./lessons/02-a.md', doc('a', 'Plugins: a start'))?.title).toBe('Plugins: a start');
  });

  it('accepts Windows line endings and a BOM', () => {
    const raw = '\uFEFF' + doc('a').replace(/\n/g, '\r\n');
    const lesson = parseLesson('./lessons/01-a.md', raw);
    expect(lesson?.id).toBe('a');
    expect(lesson?.body).toBe('Body a');
  });

  it('skips a file with no frontmatter, a missing key or a bad file name', () => {
    expect(parseLesson('./lessons/01-a.md', 'no frontmatter')).toBeNull();
    expect(parseLesson('./lessons/01-a.md', '---\nid: a\ntitle: T\n---\nbody')).toBeNull();
    expect(parseLesson('./lessons/notes.md', doc('a'))).toBeNull();
  });
});

describe('loadLessons', () => {
  it('sorts by the number in the file name, not by path text', () => {
    const out = loadLessons({
      './lessons/10-c.md': doc('c'),
      './lessons/02-b.md': doc('b'),
      './lessons/90-z.md': doc('z'),
      './lessons/01-a.md': doc('a'),
    });
    expect(out.map(l => l.id)).toEqual(['a', 'b', 'c', 'z']);
    expect(Object.keys(out[0]).sort()).toEqual(['body', 'id', 'summary', 'title']);
  });
});

describe('shipped lessons', () => {
  it('loads at least the first eleven lessons in order', () => {
    expect(lessons.length).toBeGreaterThanOrEqual(11);
    expect(lessons[0].id).toBe('how-fo4-loads-data');
    expect(getLesson('packaging-your-mod')).toBe(lessons.find(l => l.id === 'packaging-your-mod'));
    expect(getLesson('nope')).toBeUndefined();
  });

  it('gives every lesson an id, title, summary and body, with unique ids', () => {
    for (const l of lessons) {
      expect(l.id).toMatch(/^[a-z0-9-]+$/);
      expect(l.title.length).toBeGreaterThan(0);
      expect(l.summary.length).toBeGreaterThan(0);
      expect(l.body.length).toBeGreaterThan(0);
    }
    expect(new Set(lessons.map(l => l.id)).size).toBe(lessons.length);
  });

  it('drops no lesson file silently', () => {
    const files = import.meta.glob('./lessons/*.md', { query: '?raw', import: 'default', eager: true });
    expect(lessons.length).toBe(Object.keys(files).length);
  });

  it('only uses Show me targets that exist and has no emoji', () => {
    for (const l of lessons) {
      for (const m of l.body.matchAll(/\]\(show:([^)]+)\)/g)) {
        expect(SHOW_ME_TARGETS[m[1]], `${l.id} links show:${m[1]}`).toBeDefined();
      }
      expect(l.body, l.id).not.toMatch(/\p{Extended_Pictographic}/u);
    }
  });
});

describe('showMeStep', () => {
  it('builds a tour step for a known target and null for an unknown one', () => {
    const step = showMeStep('tab-papyrus');
    expect(step).toMatchObject({ id: 'tutorial-tab-papyrus', targetView: 'papyrus', anchorSelector: '[data-tour="tab-papyrus"]' });
    expect(showMeStep('missing')).toBeNull();
    expect(SHOW_ME_PREFIX).toBe('show:');
  });
});
