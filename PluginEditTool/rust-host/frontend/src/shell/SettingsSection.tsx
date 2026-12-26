import type { ReactNode } from 'react';
import { SECTIONS } from './settingsModel';

export default function Section({ id, children }: { id: string; children: ReactNode }) {
  const title = SECTIONS.find(x => x.id === id)?.title;
  return (
    <section id={`settings-${id}`} className="settings-card">
      <h3>{title}</h3>
      {children}
    </section>
  );
}
