import { useState } from 'react';

export const TUTORIAL_PROGRESS_KEY = 'fo4ide.tutorial.progress.v1';

function read(): string[] {
  try {
    const parsed: unknown = JSON.parse(localStorage.getItem(TUTORIAL_PROGRESS_KEY) ?? '[]');
    return Array.isArray(parsed) ? parsed.filter((v): v is string => typeof v === 'string') : [];
  } catch {
    return [];
  }
}

export function useTutorialProgress() {
  const [done, setDone] = useState<string[]>(read);
  const save = (next: string[]) => {
    setDone(next);
    try {
      localStorage.setItem(TUTORIAL_PROGRESS_KEY, JSON.stringify(next));
    } catch {
      return;
    }
  };
  const isDone = (id: string) => done.includes(id);
  const setLessonDone = (id: string, value: boolean) => {
    if (isDone(id) === value) return;
    save(value ? [...done, id] : done.filter(d => d !== id));
  };
  return { isDone, setLessonDone, reset: () => save([]) };
}
