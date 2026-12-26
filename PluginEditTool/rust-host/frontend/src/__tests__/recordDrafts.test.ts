import { describe, expect, it } from 'vitest';
import {
  createdKey, isEmptyLinkValue, isHiddenBase, isProse, labelFor, LOCALIZED_VALUE, ownerOf, prettyLabel,
} from '../Editors/record/recordModel';

describe('record field helpers', () => {
  it('extracts a created record FormKey from object or JSON replies and ignores missing keys', () => {
    expect(createdKey({ formKey: '000A00:Patch.esp' })).toBe('000A00:Patch.esp');
    expect(createdKey(JSON.stringify({ formKey: '000A01:Patch.esp' }))).toBe('000A01:Patch.esp');
    expect(createdKey({})).toBeUndefined();
    expect(createdKey(null)).toBeUndefined();
  });

  it('treats empty, NULL and zero-form links as empty and splits owner plugins from FormKeys', () => {
    expect(isEmptyLinkValue('')).toBe(true);
    expect(isEmptyLinkValue('NULL')).toBe(true);
    expect(isEmptyLinkValue('000000:Fallout4.esm')).toBe(true);
    expect(isEmptyLinkValue('000800:Mod.esp')).toBe(false);
    expect(ownerOf('000800:Mod.esp')).toBe('Mod.esp');
  });

  it('labels and hides authoring-only fields and keeps prose sections readable', () => {
    expect(labelFor('SomeField')).toBe(prettyLabel('SomeField'));
    expect(labelFor('SomeField', { label: 'Custom' })).toBe('Custom');
    expect(isProse('Full')).toBe(true);
    expect(isProse('BlurRadius')).toBe(false);
    expect(isHiddenBase('Authoring\\Created')).toBe(true);
    expect(isHiddenBase('Full')).toBe(false);
    expect(LOCALIZED_VALUE).toBe('<opaque/localized>');
  });
});
