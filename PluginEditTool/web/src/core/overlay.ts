export function keepInViewport(el: HTMLElement | null): void {
  if (!el) return;
  const r = el.getBoundingClientRect();
  const margin = 8;
  if (r.bottom > window.innerHeight - margin) el.style.top = `${Math.max(margin, window.innerHeight - margin - r.height)}px`;
  if (r.right > window.innerWidth - margin) el.style.left = `${Math.max(margin, window.innerWidth - margin - r.width)}px`;
}

export function focusOnMount(el: HTMLElement | null): void {
  if (el && !el.contains(document.activeElement)) el.focus();
}
