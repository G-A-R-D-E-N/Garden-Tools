import { errorMessage } from '../core/errors';

export function rejectionMessage(reason: unknown): string {
  if (typeof reason === 'string' && reason.trim()) return `Unexpected error: ${reason}`;
  const message = errorMessage(reason);
  if (message) return `Unexpected error: ${message}`;
  if (reason && typeof reason === 'object') {
    const error = (reason as { error?: unknown; Error?: unknown }).error ?? (reason as { Error?: unknown }).Error;
    const nested = typeof error === 'string' ? error : errorMessage(error);
    if (nested) return `Unexpected error: ${nested}`;
  }
  return 'Unexpected error. See the log file for details.';
}
