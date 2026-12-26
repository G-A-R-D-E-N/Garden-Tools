import { configure } from '@testing-library/react';
import editorSchemas from '../../../../Radicle/schema/fallout4/editor_schemas.json';
import { setFo4Schemas, type Fo4SchemaTables } from './core/fo4Schema';
import { WELCOME_STORAGE_KEY } from './shell/community';

configure({ asyncUtilTimeout: 5000 });
setFo4Schemas(editorSchemas as Fo4SchemaTables);

// Tests run as a returning user, so the first-run welcome popup stays closed even after localStorage.clear().
const { clear, setItem } = Storage.prototype;
Storage.prototype.clear = function clearKeepingWelcomeSeen() {
  clear.call(this);
  setItem.call(this, WELCOME_STORAGE_KEY, '1');
};
localStorage.setItem(WELCOME_STORAGE_KEY, '1');
