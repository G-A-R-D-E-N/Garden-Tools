use std::collections::HashMap;

use radicle_ffi::localization::StringSource;

// Builds and reads fixture table files without a Radicle library; a payload keeps its NUL.
pub(super) struct BinaryStringTable {
    pub(super) entries: Vec<(u32, usize)>,
    pub(super) payloads: Vec<Vec<u8>>,
}

impl BinaryStringTable {
    pub(super) fn parse(bytes: &[u8], kind: StringSource) -> Option<Self> {
        let read = |at: usize| -> Option<usize> { Some(u32::from_le_bytes(bytes.get(at..at + 4)?.try_into().ok()?) as usize) };
        let count = read(0)?;
        let data_start = 8 + count * 8;
        let data = bytes.get(data_start..data_start + read(4)?)?;
        let mut entries = Vec::with_capacity(count);
        let mut payloads = Vec::new();
        let mut interned: HashMap<usize, usize> = HashMap::new();
        for row in 0..count {
            let (id, offset) = (read(8 + row * 8)? as u32, read(12 + row * 8)?);
            let index = match interned.get(&offset) {
                Some(&index) => index,
                None => {
                    let rest = data.get(offset..)?;
                    let payload = if kind == StringSource::Normal {
                        &rest[..=rest.iter().position(|&b| b == 0)?]
                    } else {
                        let length = u32::from_le_bytes(rest.get(..4)?.try_into().ok()?) as usize;
                        rest.get(4..4 + length)?
                    };
                    payloads.push(payload.to_vec());
                    interned.insert(offset, payloads.len() - 1);
                    payloads.len() - 1
                }
            };
            entries.push((id, index));
        }
        Some(Self { entries, payloads })
    }

    pub(super) fn serialize(&self, kind: StringSource) -> Option<Vec<u8>> {
        let mut data = Vec::new();
        let mut directory = Vec::with_capacity(self.entries.len() * 8);
        let mut written = HashMap::new();
        // Radicle refuses a table whose IDs are not strictly ascending.
        let mut entries = self.entries.clone();
        entries.sort_unstable_by_key(|&(id, _)| id);
        for (id, index) in entries {
            let offset = *written.entry(index).or_insert_with(|| {
                let offset = data.len() as u32;
                let payload = &self.payloads[index];
                if kind != StringSource::Normal {
                    data.extend_from_slice(&(payload.len() as u32).to_le_bytes());
                }
                data.extend_from_slice(payload);
                offset
            });
            directory.extend_from_slice(&id.to_le_bytes());
            directory.extend_from_slice(&offset.to_le_bytes());
        }
        let mut out = Vec::with_capacity(8 + directory.len() + data.len());
        out.extend_from_slice(&u32::try_from(self.entries.len()).ok()?.to_le_bytes());
        out.extend_from_slice(&u32::try_from(data.len()).ok()?.to_le_bytes());
        out.extend_from_slice(&directory);
        out.extend_from_slice(&data);
        Some(out)
    }
}
