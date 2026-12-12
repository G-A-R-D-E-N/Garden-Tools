export type StartupView = 'conflicts' | null;

const VIEW_PARAM = 'view';
const FILTER_PARAM = 'filter';

interface Startup { view: StartupView; filter: string | null }

let consumed: Startup | undefined;

const queryOf = (hash: string): string => hash.split('?')[1] ?? '';

export function parseStartupView(hash: string): StartupView {
  return new URLSearchParams(queryOf(hash)).get(VIEW_PARAM) === 'conflicts' ? 'conflicts' : null;
}

export function parseStartupFilter(hash: string): string | null {
  return new URLSearchParams(queryOf(hash)).get(FILTER_PARAM)?.trim() || null;
}

// Invariant: the options are read once and removed from the address, so a reload or a popout never reapplies them.
function take(): Startup {
  if (consumed !== undefined) return consumed;
  consumed = { view: parseStartupView(window.location.hash), filter: parseStartupFilter(window.location.hash) };
  const [route, query = ''] = window.location.hash.split('?');
  const params = new URLSearchParams(query);
  if (params.has(VIEW_PARAM) || params.has(FILTER_PARAM)) {
    params.delete(VIEW_PARAM);
    params.delete(FILTER_PARAM);
    const rest = params.toString();
    const hash = rest ? `${route}?${rest}` : route;
    window.history.replaceState(null, '', `${window.location.pathname}${window.location.search}${hash}`);
  }
  return consumed;
}

export const takeStartupView = (): StartupView => take().view;

export const takeStartupFilter = (): string | null => take().filter;

export function resetStartupViewForTest(): void {
  consumed = undefined;
}
