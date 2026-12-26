import { describe, expect, it } from 'vitest';
import { menuEntries } from '../assetBrowser/menuModel';

describe('asset browser menuEntries', () => {
  it('offers single-item labels and disables model path copy when nothing has a model', () => {
    const entries = menuEntries(1, false);
    expect(entries).toHaveLength(7);
    expect(entries.map(entry => entry.action)).toEqual([
      'placeViewCentre', 'placeOrigin', 'copyHexId', 'copyEditorId', 'copyModelPath', 'copyFormKey', 'preview',
    ]);
    expect(entries.find(entry => entry.action === 'placeViewCentre')?.label).toBe('Place at view centre');
    expect(entries.find(entry => entry.action === 'copyModelPath')?.disabled).toBe(true);
  });

  it('scales labels to the selection count and allows model path copy when a model exists', () => {
    const entries = menuEntries(3, true);
    expect(entries.find(entry => entry.action === 'placeOrigin')?.label).toBe('Place 3 at cell origin');
    expect(entries.find(entry => entry.action === 'copyEditorId')?.label).toBe('Copy 3 editor IDs');
    expect(entries.find(entry => entry.action === 'copyFormKey')?.label).toBe('Copy 3 form keys');
    expect(entries.find(entry => entry.action === 'copyModelPath')).toMatchObject({
      label: 'Copy 3 model paths',
      disabled: false,
    });
    expect(entries.find(entry => entry.action === 'preview')?.label).toBe('Preview at view centre');
  });
});
