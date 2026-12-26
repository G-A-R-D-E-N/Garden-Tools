use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, PoisonError};
use std::time::SystemTime;

/// An index over a full load order is large, so only the last few are kept.
const KEPT: usize = 2;

#[derive(Clone, PartialEq, Eq)]
pub(crate) struct StackKey {
    roots: Vec<PathBuf>,
    archives: Vec<(PathBuf, Option<(u64, SystemTime)>)>,
}

impl StackKey {
    pub(crate) fn new(roots: &[PathBuf], archives: &[PathBuf]) -> Self {
        Self {
            roots: roots.to_vec(),
            archives: archives.iter().map(|path| (path.clone(), stamp(path))).collect(),
        }
    }
}

fn stamp(path: &Path) -> Option<(u64, SystemTime)> {
    let meta = fs::metadata(path).ok()?;
    Some((meta.len(), meta.modified().ok()?))
}

pub(crate) struct StackCache<T> {
    // Newest last. Constraint: held while opening, so parallel callers index the archives once.
    entries: Mutex<Vec<(StackKey, Arc<T>)>>,
}

impl<T> StackCache<T> {
    pub(crate) const fn new() -> Self {
        Self { entries: Mutex::new(Vec::new()) }
    }

    pub(crate) fn get_or_open<E>(&self, key: StackKey, open: impl FnOnce() -> Result<T, E>) -> Result<Arc<T>, E> {
        let mut entries = self.entries.lock().unwrap_or_else(PoisonError::into_inner);
        if let Some(found) = entries.iter().position(|(held, _)| *held == key) {
            let entry = entries.remove(found);
            let value = Arc::clone(&entry.1);
            entries.push(entry);
            return Ok(value);
        }
        let value = Arc::new(open()?);
        if entries.len() == KEPT {
            entries.remove(0);
        }
        entries.push((key, Arc::clone(&value)));
        Ok(value)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::cell::Cell;

    fn open(cache: &StackCache<u32>, key: StackKey, opens: &Cell<u32>) -> u32 {
        *cache
            .get_or_open(key, || {
                opens.set(opens.get() + 1);
                Ok::<_, ()>(opens.get())
            })
            .unwrap()
    }

    // Regression: reindexing every archive on each call, or serving an index of an archive that has since changed.
    #[test]
    fn reuses_an_index_until_an_archive_changes() {
        let dir = std::env::temp_dir().join(format!("fo4ide-stack-cache-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let ba2 = dir.join("a.ba2");
        fs::write(&ba2, b"one").unwrap();
        let roots = vec![dir.clone()];
        let archives = vec![ba2.clone()];
        let cache = StackCache::new();
        let opens = Cell::new(0);

        assert_eq!(open(&cache, StackKey::new(&roots, &archives), &opens), 1);
        assert_eq!(open(&cache, StackKey::new(&roots, &archives), &opens), 1);
        fs::write(&ba2, b"rewritten").unwrap();
        assert_eq!(open(&cache, StackKey::new(&roots, &archives), &opens), 2);
        fs::remove_dir_all(&dir).unwrap();
    }

    // Regression: a failed open being remembered, or the cache growing without bound.
    #[test]
    fn forgets_failures_and_the_least_recently_used_index() {
        let key = |name: &str| StackKey::new(&[PathBuf::from(name)], &[]);
        let cache = StackCache::new();
        let opens = Cell::new(0);

        assert!(cache.get_or_open(key("a"), || Err::<u32, _>("broken")).is_err());
        assert_eq!(open(&cache, key("a"), &opens), 1);
        assert_eq!(open(&cache, key("b"), &opens), 2);
        assert_eq!(open(&cache, key("a"), &opens), 1);
        assert_eq!(open(&cache, key("c"), &opens), 3);
        assert_eq!(open(&cache, key("a"), &opens), 1);
        assert_eq!(open(&cache, key("b"), &opens), 4);
    }
}
