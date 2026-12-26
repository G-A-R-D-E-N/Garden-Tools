import { useRef, useState } from 'react';
import type {
  SkippedStringArchive, StringLookupRow, StringsHost, StringsPage, StringTableInfo, StringTablesResult,
} from '../../core/backend';
import { errorText } from '../../core/errors';

export const PAGE_SIZE = 200;

export interface Editing { id: number; index: number; }

export function useStringRows(strings: StringsHost | undefined) {
  const [page, setPage] = useState<StringsPage | null>(null);
  const [lookup, setLookup] = useState<StringLookupRow[] | null>(null);
  const [editing, setEditing] = useState<Editing | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const pageSeqRef = useRef(0);

  const readPage = (p: string, lang: string, t: string, filter: string, start: number) => {
    setLookup(null);
    setEditing(null);
    if (!strings || !p || !t) return;
    const mySeq = ++pageSeqRef.current;
    setBusy(true);
    strings.GetStrings(p, lang, t, filter, start, PAGE_SIZE)
      .then(raw => {
        if (pageSeqRef.current !== mySeq) return;
        setPage(JSON.parse(raw) as StringsPage);
        setNotice('');
        setError('');
      })
      .catch(e => {
        if (pageSeqRef.current !== mySeq) return;
        setPage(null);
        const message = errorText(e);
        if (message.includes('not migrated')) {
          setError('');
          setNotice('String-table row browsing is moving to the Radicle C-ABI in the follow-up PR; table listing still loads live.');
        } else {
          setNotice('');
          setError('Could not read strings: ' + message);
        }
      })
      .finally(() => { if (pageSeqRef.current === mySeq) setBusy(false); });
  };

  const lookupId = (plugin: string, language: string, id: number) => {
    if (!strings) return;
    const mySeq = ++pageSeqRef.current;
    setBusy(true);
    strings.LookupString(plugin, language, id)
      .then(raw => {
        if (pageSeqRef.current !== mySeq) return;
        setPage(null);
        setLookup(JSON.parse(raw) as StringLookupRow[]);
        setNotice('');
        setError('');
      })
      .catch(e => {
        if (pageSeqRef.current !== mySeq) return;
        setLookup(null);
        setError('Could not look up string: ' + errorText(e));
      })
      .finally(() => { if (pageSeqRef.current === mySeq) setBusy(false); });
  };

  const clear = () => {
    ++pageSeqRef.current;
    setPage(null);
    setLookup(null);
    setNotice('');
    setError('');
    setBusy(false);
  };

  return { page, lookup, editing, setEditing, busy, setBusy, error, setError, notice, readPage, lookupId, clear };
}

export function useStringTables(strings: StringsHost | undefined, rows: ReturnType<typeof useStringRows>) {
  const [tables, setTables] = useState<StringTableInfo[]>([]);
  const [skipped, setSkipped] = useState<SkippedStringArchive[]>([]);
  const [table, setTable] = useState('');
  const [listed, setListed] = useState(false);
  const tableSeqRef = useRef(0);

  const loadTables = (p: string, lang: string, preferred: string, filter: string, start = 0) => {
    const mySeq = ++tableSeqRef.current;
    rows.clear();
    setTables([]);
    setSkipped([]);
    setTable('');
    setListed(false);
    if (!strings || !p) return;
    strings.ListStringTables(p, lang)
      .then(raw => {
        if (tableSeqRef.current !== mySeq) return;
        const result = JSON.parse(raw) as StringTablesResult;
        const chosen = result.tables.find(t => t.kind === preferred)?.kind ?? result.tables[0]?.kind ?? '';
        setTables(result.tables);
        setSkipped(result.skippedArchives);
        setTable(chosen);
        setListed(true);
        rows.readPage(p, lang, chosen, filter, start);
      })
      .catch(e => {
        if (tableSeqRef.current !== mySeq) return;
        rows.setError('Could not list string tables: ' + errorText(e));
      });
  };

  return { tables, skipped, listed, table, setTable, loadTables };
}
