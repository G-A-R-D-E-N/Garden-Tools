import { createContext, useContext, type ReactNode } from 'react';
import { Copy } from 'lucide-react';

type SectionMemory = {
  formKey: string;
  open: Record<string, boolean>;
  setOpen: (key: string, open: boolean) => void;
};
const SectionMemoryContext = createContext<SectionMemory | null>(null);

export function SectionMemoryProvider({ value, children }: { value: SectionMemory; children: ReactNode }) {
  return <SectionMemoryContext.Provider value={value}>{children}</SectionMemoryContext.Provider>;
}

export function Section({ title, defaultOpen = true, children }: { title: string; defaultOpen?: boolean; children: ReactNode }) {
  const memory = useContext(SectionMemoryContext);
  const key = `${memory?.formKey ?? ''}|${title}`;
  return (
    <details
      className="ref-section"
      open={memory?.open[key] ?? defaultOpen}
      onToggle={e => memory?.setOpen(key, e.currentTarget.open)}
    >
      <summary>{title}</summary>
      <div className="ref-section-body">{children}</div>
    </details>
  );
}

export function Row({ label, children }: { label: string; children: ReactNode }) {
  return (
    <div className="cell-selected-row ref-row">
      <span>{label}</span>
      <strong>{children}</strong>
    </div>
  );
}

export function CopyButton({ label, text }: { label: string; text: string }) {
  return (
    <button className="papyrus-copy ref-copy" onClick={() => void navigator.clipboard?.writeText(text).catch(() => undefined)}>
      <Copy size={12} /> {label}
    </button>
  );
}
