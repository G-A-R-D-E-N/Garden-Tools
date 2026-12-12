import { NATIVE_HOST_AT_LOAD, installCloseGuard } from './core/closeGuard.ts'
import './core/hostbridge.ts'
import './core/navGuard.ts'
import './i18n'
import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import './index.css'
import App from './App.tsx'
import { ErrorBoundary } from './core/ErrorBoundary.tsx'

installCloseGuard({
  target: window,
  nativeHost: NATIVE_HOST_AT_LOAD,
  readStatus: () => window.chrome?.webview?.hostObjects?.appInterop?.GetMo2Status() ?? Promise.resolve(null),
  isHidden: () => document.hidden,
})

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <ErrorBoundary>
      <App />
    </ErrorBoundary>
  </StrictMode>,
)
