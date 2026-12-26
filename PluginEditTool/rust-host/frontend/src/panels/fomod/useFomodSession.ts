import { useState } from 'react';
import type { FomodDocument, FomodFinding, FomodHost } from '../../core/hosts/fomod';
import { errorText } from '../../core/errors';
import { type Sel, withDefaults } from './fomodModel';

const summary = (counts: { errors: number; warnings: number }) => `${counts.errors} errors, ${counts.warnings} warnings.`;

export function useFomodSession(host: FomodHost) {
  const [folder, setFolder] = useState('');
  const [folderInput, setFolderInput] = useState(() => localStorage.getItem('fomod.folder') ?? '');
  const [readErrors, setReadErrors] = useState<string[]>([]);
  const [doc, setDoc] = useState<FomodDocument | null>(null);
  const [savedDoc, setSavedDoc] = useState<FomodDocument | null>(null);
  const [sel, setSel] = useState<Sel>({ kind: 'info' });
  const [findings, setFindings] = useState<FomodFinding[]>([]);
  const [notes, setNotes] = useState<string[]>([]);
  const [status, setStatus] = useState('');
  const [problem, setProblem] = useState('');
  const [xml, setXml] = useState<{ info: string; module: string } | null>(null);
  const [busy, setBusy] = useState(false);

  const run = async (task: () => Promise<void>) => {
    setBusy(true);
    setProblem('');
    try {
      await task();
    } catch (error) {
      setProblem(errorText(error));
    } finally {
      setBusy(false);
    }
  };

  const open = (path: string) => run(async () => {
    const result = await host.Read(path);
    setFolder(path);
    setFolderInput(path);
    setReadErrors(result.errors);
    localStorage.setItem('fomod.folder', path);
    const loaded = withDefaults(result.document);
    setDoc(loaded);
    setSavedDoc(loaded);
    setNotes(result.notes);
    setFindings([]);
    setXml(null);
    setSel({ kind: 'info' });
    if (result.errors.length > 0) setProblem(result.errors.join(' '));
    setStatus(result.infoExists || result.moduleExists ? 'FOMOD loaded.' : 'No FOMOD in this folder yet. Fill it in and save.');
  });

  const browse = () => run(async () => {
    const picked = await host.BrowseForFolder('Pick the mod folder');
    if (picked) await open(picked);
  });

  const validate = () => run(async () => {
    if (!doc) return;
    const result = await host.Validate(folder, doc);
    setFindings(result.findings);
    setStatus(`Checked: ${summary(result.counts)}`);
  });

  const preview = () => run(async () => {
    if (!doc) return;
    const result = await host.Write(folder, doc, true);
    setFindings(result.findings);
    setXml({ info: result.infoXml ?? '', module: result.moduleXml ?? '' });
    setStatus(`Preview only, nothing written. ${summary(result.counts)}`);
  });

  const save = () => run(async () => {
    if (!doc) return;
    if (readErrors.length > 0) {
      throw new Error(`Not saved: the existing installer files could not be read (${readErrors.join(' ')}). Fix them and open the folder again, or use Start new config to replace them.`);
    }
    const result = await host.Write(folder, doc, false);
    setFindings(result.findings);
    setXml(null);
    setSavedDoc(doc);
    setStatus(`Saved ${result.written.length} files${result.backups.length ? `, ${result.backups.length} backed up as .bak` : ''}. ${summary(result.counts)}`);
  });

  const edit = (fn: (current: FomodDocument) => FomodDocument) => {
    if (!doc) return;
    setDoc(fn(doc));
  };

  const startNew = () => {
    setReadErrors([]);
    setProblem('');
    setStatus('Starting a new config. Save replaces the unreadable files.');
  };

  return {
    folder, folderInput, setFolderInput, readErrors, doc, dirty: doc !== savedDoc, sel, setSel,
    findings, notes, status, problem, xml, busy, open, browse, validate, preview, save, edit, startNew,
  };
}

export type FomodSession = ReturnType<typeof useFomodSession>;
