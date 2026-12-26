import { useEffect, useRef, useState } from 'react';

export interface NifOpenRequest { path: string }

export function useNifOpen({ openRequest, onOpenRequestHandled, setNifPath, openPath }: {
  openRequest: NifOpenRequest | null;
  onOpenRequestHandled: (() => void) | undefined;
  setNifPath: (path: string) => void;
  openPath: (path: string) => void;
}) {
  const openPathRef = useRef(openPath);
  useEffect(() => { openPathRef.current = openPath; });
  const [takenRequest, setTakenRequest] = useState<NifOpenRequest | null>(null);
  if (openRequest !== takenRequest) {
    setTakenRequest(openRequest);
    if (openRequest) setNifPath(openRequest.path);
  }
  useEffect(() => {
    if (!openRequest) return;
    onOpenRequestHandled?.();
    openPathRef.current(openRequest.path);
  }, [openRequest, onOpenRequestHandled]);
}
