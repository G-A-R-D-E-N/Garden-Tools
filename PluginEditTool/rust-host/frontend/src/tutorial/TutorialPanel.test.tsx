import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import '../i18n';
import TutorialPanel from './TutorialPanel';
import { lessons } from './lessons';
import { TUTORIAL_PROGRESS_KEY } from './useTutorialProgress';

beforeEach(() => localStorage.clear());
afterEach(cleanup);

const stored = () => JSON.parse(localStorage.getItem(TUTORIAL_PROGRESS_KEY) ?? '[]') as string[];

describe('TutorialPanel', () => {
  it('opens on the first lesson and cannot go back', () => {
    render(<TutorialPanel onShowMe={() => {}} />);
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[0].title);
    expect((screen.getByRole('button', { name: 'Previous' }) as HTMLButtonElement).disabled).toBe(true);
    expect(screen.getByRole('status').textContent).toBe(`0 of ${lessons.length} lessons done`);
  });

  it('Next moves on, marks the lesson done and saves progress', () => {
    render(<TutorialPanel onShowMe={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: 'Next lesson' }));
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[1].title);
    expect(stored()).toEqual([lessons[0].id]);
    expect(screen.getByRole('status').textContent).toBe(`1 of ${lessons.length} lessons done`);
    fireEvent.click(screen.getByRole('button', { name: 'Previous' }));
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[0].title);
  });

  it('resumes at the first lesson not done', () => {
    localStorage.setItem(TUTORIAL_PROGRESS_KEY, JSON.stringify([lessons[0].id, lessons[1].id]));
    render(<TutorialPanel onShowMe={() => {}} />);
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[2].title);
  });

  it('opens the requested lesson instead of the first one not done', () => {
    render(<TutorialPanel onShowMe={() => {}} initialLessonId={lessons[3].id} />);
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[3].title);
    cleanup();
    render(<TutorialPanel onShowMe={() => {}} initialLessonId="no-such-lesson" />);
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[0].title);
  });

  it('picks a lesson from the list, toggles done and resets', () => {
    render(<TutorialPanel onShowMe={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: lessons[3].title }));
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(lessons[3].title);
    fireEvent.click(screen.getByRole('button', { name: 'Mark as done' }));
    expect(stored()).toEqual([lessons[3].id]);
    fireEvent.click(screen.getByRole('button', { name: 'Mark as not done' }));
    expect(stored()).toEqual([]);
    fireEvent.click(screen.getByRole('button', { name: 'Mark as done' }));
    fireEvent.click(screen.getByRole('button', { name: 'Reset progress' }));
    expect(stored()).toEqual([]);
  });

  it('ignores corrupt stored progress', () => {
    localStorage.setItem(TUTORIAL_PROGRESS_KEY, '{not json');
    render(<TutorialPanel onShowMe={() => {}} />);
    expect(screen.getByRole('status').textContent).toBe(`0 of ${lessons.length} lessons done`);
  });

  it('turns a show: link into a Show me button that reports the target id', () => {
    const onShowMe = vi.fn();
    render(<TutorialPanel onShowMe={onShowMe} />);
    fireEvent.click(screen.getByRole('button', { name: /Show me: Show the Tools menu/ }));
    expect(onShowMe).toHaveBeenCalledWith('tools-menu');
  });

  it('shows Finish on the last lesson', () => {
    render(<TutorialPanel onShowMe={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: lessons[lessons.length - 1].title }));
    expect(screen.getByRole('button', { name: 'Finish' })).toBeTruthy();
  });
});
