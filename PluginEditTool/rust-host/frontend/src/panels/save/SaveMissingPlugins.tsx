import { ChevronDown, ChevronRight, Copy, ShieldAlert, ShieldQuestion } from 'lucide-react';
import { useState } from 'react';
import type { SaveAnalysis } from '../../core/hosts/save';
import type { InspectorTab } from './saveClient';

interface SaveMissingPluginsProps {
  analysis: SaveAnalysis;
  onSelectTab: (tab: InspectorTab) => void;
}

export default function SaveMissingPlugins({ analysis, onSelectTab }: SaveMissingPluginsProps) {
  const { pluginCheck, health } = analysis;
  const [open, setOpen] = useState(false);
  const [query, setQuery] = useState('');
  const [copied, setCopied] = useState('');
  const [copyError, setCopyError] = useState('');

  if (!pluginCheck.available) {
    return (
      <div className="save-plugin-check" role="status">
        <ShieldQuestion size={14} />
        <span>Missing plugins were not checked. {pluginCheck.reason}</span>
      </div>
    );
  }

  const missing = [...health.missingPlugins, ...health.missingLightPlugins];
  if (missing.length === 0) {
    return (
      <div className="save-plugin-check" role="status">
        <span>Every plugin in this save is active in {pluginCheck.source}.</span>
      </div>
    );
  }

  const needle = query.trim().toLowerCase();
  const shown = needle ? missing.filter((name) => name.toLowerCase().includes(needle)) : missing;
  const text = shown.join('\n');
  const copy = () => {
    const clipboard = navigator.clipboard;
    if (!clipboard?.writeText) {
      setCopied('');
      setCopyError('Copy failed');
      return;
    }
    void clipboard.writeText(text).then(
      () => {
        setCopied(text);
        setCopyError('');
      },
      () => {
        setCopied('');
        setCopyError('Copy failed');
      },
    );
  };

  return (
    <div className="save-missing-box">
      <div className="save-missing-bar">
        <button
          type="button"
          className="save-missing-toggle"
          aria-expanded={open}
          onClick={() => setOpen(!open)}
        >
          {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          <ShieldAlert size={14} />
          <span>
            {missing.length.toLocaleString()} missing plugin{missing.length === 1 ? '' : 's'}
          </span>
          <span className="save-meta-muted">not active in {pluginCheck.source}</span>
        </button>
        <button type="button" className="save-btn-sm" onClick={copy} disabled={shown.length === 0}>
          <Copy size={12} /> {copied !== '' && copied === text ? 'Copied' : needle ? `Copy ${shown.length} shown` : 'Copy all'}
        </button>
        {copyError && <span className="save-meta-muted" role="alert">{copyError}</span>}
      </div>
      {open && (
        <div className="save-missing-body">
          <div className="save-missing-tools">
            <input
              type="search"
              className="save-path-input"
              aria-label="Search missing plugins"
              placeholder="Search missing plugins"
              value={query}
              onChange={(event) => setQuery(event.target.value)}
            />
            <button type="button" className="save-btn-sm" onClick={() => onSelectTab('plugins')}>
              View in Plugins tab
            </button>
          </div>
          <p className="save-meta-muted">Cleaning treats these as removed mods, including any that are only switched off.</p>
          <ul className="save-missing-list">
            {shown.map((name) => (
              <li key={name}>{name}</li>
            ))}
            {shown.length === 0 && <li className="save-meta-muted">No matching plugins.</li>}
          </ul>
        </div>
      )}
    </div>
  );
}
