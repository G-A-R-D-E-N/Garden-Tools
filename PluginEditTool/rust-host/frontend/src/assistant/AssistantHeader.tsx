import { Eraser, EyeOff, Minus } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import HelperIcon from './HelperIcon';

interface AssistantHeaderProps {
  onClear: () => void;
  onHide: () => void;
  onMinimise: () => void;
}

export default function AssistantHeader({ onClear, onHide, onMinimise }: AssistantHeaderProps) {
  const { t } = useTranslation();
  return (
    <header className="assistant-header">
      <span className="assistant-title"><HelperIcon size={16} /> {t('assistant.title')}</span>
      <button type="button" className="assistant-icon" onClick={onClear}
        title={t('assistant.clear')} aria-label={t('assistant.clear')}><Eraser size={14} /></button>
      <button type="button" className="assistant-icon" onClick={onHide}
        title={t('assistant.hide')} aria-label={t('assistant.hide')}><EyeOff size={14} /></button>
      <button type="button" className="assistant-icon" onClick={onMinimise}
        title={t('assistant.minimise')} aria-label={t('assistant.minimise')}><Minus size={14} /></button>
    </header>
  );
}
