import js from '@eslint/js'
import globals from 'globals'
import reactHooks from 'eslint-plugin-react-hooks'
import reactRefresh from 'eslint-plugin-react-refresh'
import tseslint from 'typescript-eslint'
import { defineConfig, globalIgnores } from 'eslint/config'

export default defineConfig([
  globalIgnores(['dist']),
  {
    files: ['**/*.{ts,tsx}'],
    extends: [
      js.configs.recommended,
      tseslint.configs.recommended,
      reactHooks.configs.flat.recommended,
      reactRefresh.configs.vite,
    ],
    languageOptions: {
      globals: globals.browser,
    },
  },
  {
    files: ['src/panels/cell/CellPanel.tsx'],
    rules: {
      'no-empty': ['error', { allowEmptyCatch: true }],
    },
  },
  {
    files: ['src/panels/cell/cellDetailTab.ts', 'src/Editors/dialogue/VoiceFiles.tsx', 'src/panels/fomod/FomodParts.tsx', 'src/panels/fomod/InstallerPreviewView.tsx', 'src/panels/patcherini/PatcherIniPanel.tsx'],
    rules: {
      'react-hooks/set-state-in-effect': 'off',
    },
  },
  {
    files: [
      'src/panels/cell/useCellSearch.ts',
      'src/panels/nif/NifConnectPoints.tsx',
      'src/panels/record/SpreadsheetPanel.tsx',
    ],
    rules: {
      'react-hooks/exhaustive-deps': 'off',
    },
  },
])
