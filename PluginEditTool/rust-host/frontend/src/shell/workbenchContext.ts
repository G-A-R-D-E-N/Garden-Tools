import { createContext, useContext } from 'react';

export const WorkbenchActiveContext = createContext(true);

export function useIsPaneActive(): boolean {
  return useContext(WorkbenchActiveContext);
}
