export default function Lines({ label, items, warn }: { label: string; items: string[]; warn?: boolean }) {
  return items.length > 0 ? (
    <ul className={warn ? 'hkx-list-warn' : 'hkx-list'} role="list" aria-label={label}>
      {items.map((item, i) => <li key={`${i}:${item}`}>{item}</li>)}
    </ul>
  ) : null;
}
