import { useState } from 'react';
import { ImagePlus } from 'lucide-react';
import { errorText, host } from './swfModel';

export function SwfImportCard({ onImport, onError }: {
  onImport: (path: string, colours: number, tolerance: number) => Promise<boolean>;
  onError: (message: string) => void;
}) {
  const [path, setPath] = useState('');
  const [colours, setColours] = useState(16);
  const [tolerance, setTolerance] = useState(0.8);
  const [working, setWorking] = useState(false);

  const browse = async () => {
    const bridge = host();
    if (!bridge) return;
    try {
      const picked = await bridge.BrowseForFile(
        'Choose an image to trace', 'Images (*.png;*.jpg;*.jpeg;*.dds)|*.png;*.jpg;*.jpeg;*.dds|All files|*.*');
      if (picked) setPath(picked);
    } catch (caught) {
      onError(errorText(caught));
    }
  };

  const run = async () => {
    const submitted = path;
    setWorking(true);
    try {
      if (await onImport(submitted.trim(), colours, tolerance)) {
        setPath(current => (current === submitted ? '' : current));
      }
    } catch (caught) {
      onError(errorText(caught));
    } finally {
      setWorking(false);
    }
  };

  const valid = Number.isInteger(colours) && colours >= 1 && colours <= 64 && tolerance >= 0 && tolerance <= 16;

  return (
    <section className="swf-card" aria-label="Import image as vector">
      <header><ImagePlus size={14} /><h5>Import image as vector</h5></header>
      <div className="swf-field swf-field-wide">
        <label htmlFor="swf-import-path">Image file</label>
        <input id="swf-import-path" value={path} onChange={event => setPath(event.target.value)}
          placeholder="PNG, JPEG or DDS in your Data, MO2 or output folder" />
      </div>
      <div className="swf-field">
        <label htmlFor="swf-import-colours">Colours (1-64)</label>
        <input id="swf-import-colours" type="number" min={1} max={64} value={colours}
          onChange={event => setColours(Number(event.target.value))} />
      </div>
      <div className="swf-field">
        <label htmlFor="swf-import-tolerance">Smoothing (px)</label>
        <input id="swf-import-tolerance" type="number" min={0} max={16} step={0.1} value={tolerance}
          onChange={event => setTolerance(Number(event.target.value))} />
      </div>
      <div className="swf-row">
        <button type="button" className="button" onClick={() => void browse()}>Browse…</button>
        <button type="button" className="button button-primary" disabled={working || !valid || !path.trim()}
          onClick={() => void run()}>Trace onto frame 1</button>
      </div>
    </section>
  );
}
