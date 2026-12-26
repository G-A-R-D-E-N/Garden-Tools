import { useEffect, useState } from 'react';
import type { CollisionGeo } from '../../util/collisionGeometry';
import type { NifGeo } from './nifGeo';

export function useCollisionLoad(loadCollision: (() => Promise<CollisionGeo>) | undefined, data: NifGeo | null) {
  const [showCollision, setShowCollision] = useState(false);
  const [collision, setCollision] = useState<CollisionGeo | null>(null);
  const [collisionError, setCollisionError] = useState('');

  useEffect(() => {
    if (!showCollision || !loadCollision) return;
    let live = true;
    loadCollision().then(
      geo => { if (live) { setCollision(geo); setCollisionError(''); } },
      err => { if (live) { setCollision(null); setCollisionError(err instanceof Error ? err.message : String(err)); } },
    );
    return () => { live = false; setCollision(null); };
  }, [showCollision, loadCollision, data]);

  return { showCollision, setShowCollision, collision, collisionError };
}
