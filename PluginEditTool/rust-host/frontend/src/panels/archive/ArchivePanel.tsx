import { useState, useEffect } from 'react';
import { Archive as ArchiveIcon, X } from 'lucide-react';
import { getArchive, type ArchivePackOptions } from '../../core/backend';
import ArchiveCompareSection from './ArchiveCompareSection';
import { ArchiveEditSection, ArchiveIdenticalSection, ArchiveInfoSection } from './ArchiveInspect';
import { ArchiveEntries, ArchiveExtractBanner, ArchiveToolbar } from './ArchiveListing';
import ArchivePackSection from './ArchivePackSection';
import ArchiveRewrite from './ArchiveRewrite';
import { readPackOptions } from './packOptionsModel';
import { setLS, useArchiveExtract, useArchiveListing, type ArchiveOpenRequest } from './useArchiveListing';
import '../papyrus/PapyrusPanel.css';
import './ArchivePanel.css';

export type { ArchiveOpenRequest };

interface Props {
  onClose: () => void;
  openRequest?: ArchiveOpenRequest | null;
  onOpenRequestHandled?: () => void;
}

export default function ArchivePanel({ onClose, openRequest = null, onOpenRequestHandled }: Props) {
  const [packOptions, setPackOptions] = useState<ArchivePackOptions>(() => readPackOptions(k => localStorage.getItem('archive.pack.' + k)));
  useEffect(() => {
    setLS('pack.shareData', packOptions.shareData ? '1' : '0');
    setLS('pack.splitMb', String(packOptions.splitMb));
    setLS('pack.compression', packOptions.compression);
  }, [packOptions]);
  const archive = getArchive();
  const list = useArchiveListing(archive, openRequest, onOpenRequestHandled);
  const extract = useArchiveExtract(archive, list);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel archive-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><ArchiveIcon size={16} /> Archive</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!archive && <div className="papyrus-warn">Archive bridge not available -- run the desktop app (not the browser dev server).</div>}

        <ArchiveToolbar archive={archive} list={list} extracting={extract.extracting} />

        <div className="archive-body">
          <ArchiveEntries archive={archive} list={list} extract={extract} />
          <ArchiveExtractBanner list={list} extract={extract} />

          {archive && (
            <ArchiveRewrite archive={archive} archivePath={list.loaded?.path ?? ''}
                            disabled={list.listBusy || extract.extracting || list.listStale} />
          )}

          <ArchiveCompareSection archive={archive} archivePath={list.archivePath} />
          <ArchivePackSection archive={archive} options={packOptions} onOptionsChange={setPackOptions} />
          {archive && (
            <>
              <ArchiveInfoSection archive={archive} archivePath={list.archivePath} />
              <ArchiveIdenticalSection archive={archive} archivePath={list.archivePath} />
              <ArchiveEditSection archive={archive} archivePath={list.archivePath} selected={Array.from(list.selected)}
                                  options={packOptions} onOptionsChange={setPackOptions} />
            </>
          )}
        </div>
      </div>
    </div>
  );
}
