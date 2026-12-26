import { describe, expect, it } from 'vitest';
import { keepInViewport } from './overlay';

const menuAt = (top: number, left: number, height: number, width: number) => {
  const el = document.createElement('div');
  el.style.top = `${top}px`; el.style.left = `${left}px`;
  el.getBoundingClientRect = () => ({ top, left, bottom: top + height, right: left + width, height, width, x: left, y: top, toJSON: () => ({}) });
  return el;
};

describe('keepInViewport', () => {
  it('moves a menu that runs off the bottom or right edge back on screen', () => {
    Object.assign(window, { innerHeight: 900, innerWidth: 1440 });
    const el = menuAt(600, 1400, 500, 220);
    keepInViewport(el);
    expect(el.style.top).toBe('392px');
    expect(el.style.left).toBe('1212px');
  });

  it('pins a menu taller than the window to the top so the CSS scroll takes over', () => {
    Object.assign(window, { innerHeight: 900, innerWidth: 1440 });
    const el = menuAt(353, 700, 1198, 220);
    keepInViewport(el);
    expect(el.style.top).toBe('8px');
    expect(el.style.left).toBe('700px');
  });
});
