export function sortMastersByLoadOrder(order: readonly string[], loadOrder: readonly string[]): string[] {
  const rank = new Map<string, number>();
  loadOrder.forEach((name, i) => { if (!rank.has(name.toLowerCase())) rank.set(name.toLowerCase(), i); });
  const missing = loadOrder.length;
  return order
    .map((name, i) => ({ name, i, r: rank.get(name.toLowerCase()) ?? missing }))
    .sort((a, b) => a.r - b.r || a.i - b.i)
    .map(x => x.name);
}

export function loadOrderNames(raw: string): string[] {
  const parsed = JSON.parse(raw) as unknown;
  if (!Array.isArray(parsed)) return [];
  const rows = parsed.map(row => (typeof row === 'string' ? { Name: row, LoadOrder: NaN } : row as { Name?: string; LoadOrder?: number }));
  const named = rows.filter(r => typeof r.Name === 'string');
  if (named.every(r => Number.isFinite(r.LoadOrder))) named.sort((a, b) => (a.LoadOrder as number) - (b.LoadOrder as number));
  return named.map(r => r.Name as string);
}
