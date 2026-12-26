import { useState } from 'react';

export function useToolTree() {
  const [closed, setClosed] = useState<Record<string, boolean>>({});
  const [query, setQuery] = useState('');
  const [selectedId, setSelectedId] = useState('');
  return { closed, setClosed, query, setQuery, selectedId, setSelectedId };
}
