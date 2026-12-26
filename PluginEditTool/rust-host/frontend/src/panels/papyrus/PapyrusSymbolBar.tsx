import { Crosshair } from 'lucide-react';
import type { PapyrusSignatureResult, PapyrusSymbolResult } from '../../core/backend';
import { baseName, signatureLabel } from './papyrusPanelHelpers';
import type { PapyrusSymbols } from './usePapyrusSymbols';

export function PapyrusSignatureBar({ signature }: { signature: PapyrusSignatureResult | null }) {
  const activeSignature = signature ? signature.signatures?.[signature.activeSignature ?? 0] : undefined;
  if (!activeSignature) return null;
  return (
    <div className="papyrus-symbol papyrus-signature">
      <span className="papyrus-symbol-sig">{signatureLabel(activeSignature, signature?.activeParameter ?? 0)}</span>
      {activeSignature.documentation && <span className="papyrus-symbol-doc">{activeSignature.documentation.trim()}</span>}
    </div>
  );
}

interface Props {
  symbolInfo: PapyrusSymbolResult | null;
  symbols: PapyrusSymbols;
  failure: (e: unknown) => void;
}

export function PapyrusSymbolBar({ symbolInfo, symbols, failure }: Props) {
  if (!symbolInfo) return null;
  const { goToDefinition, findReferences, renameAtCaret } = symbols;
  return (
    <div className={`papyrus-symbol ${symbolInfo.resolved ? '' : 'unresolved'}`}>
      <Crosshair size={13} />
      {symbolInfo.resolved ? (
        <>
          <span className="papyrus-symbol-sig">{symbolInfo.signature}</span>
          {symbolInfo.container && <span className="papyrus-symbol-in">in {symbolInfo.container}</span>}
          {symbolInfo.documentation && <span className="papyrus-symbol-doc">{symbolInfo.documentation.trim()}</span>}
          <button className="papyrus-copy" onClick={() => void goToDefinition(symbolInfo)}>
            {symbolInfo.sameFile ? 'Go to definition' : `Open ${baseName(symbolInfo.file || '')}`}
          </button>
          <button className="papyrus-copy" title="Shift+F12" onClick={() => void findReferences().catch(failure)}>Find references</button>
          <button className="papyrus-copy" title="F2" onClick={() => void renameAtCaret().catch(failure)}>Rename</button>
        </>
      ) : (
        <span className="papyrus-symbol-sig">
          No declaration found for that position. Names are resolved without a type checker,
          so a member reached through an expression (GetOwner().Foo) cannot be followed.
        </span>
      )}
    </div>
  );
}
