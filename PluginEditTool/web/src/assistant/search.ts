export type PassageSource = 'lesson' | 'help' | 'faq';

export interface Passage {
  id: string;
  source: PassageSource;
  title: string;
  text: string;
  lessonId?: string;
}

export interface Hit {
  passage: Passage;
  score: number;
}

const STOP_WORDS = new Set([
  'a', 'an', 'the', 'and', 'or', 'of', 'to', 'in', 'on', 'for', 'is', 'are', 'was', 'be', 'it', 'its', 'do', 'does',
  'how', 'what', 'why', 'when', 'where', 'which', 'who', 'can', 'could', 'should', 'i', 'my', 'me', 'you', 'your',
  'with', 'this', 'that', 'there', 'about', 'as', 'at', 'by', 'from', 'if', 'so', 'am', 'we', 'use', 'get', 'need',
]);

const K1 = 1.4;
const B = 0.75;

export function tokenize(text: string): string[] {
  const out: string[] = [];
  for (const raw of text.toLowerCase().match(/[\p{L}\p{N}]+/gu) ?? []) {
    if (STOP_WORDS.has(raw)) continue;
    const stem = raw.length > 3 && raw.endsWith('s') && !raw.endsWith('ss') ? raw.slice(0, -1) : raw;
    out.push(stem);
  }
  return out;
}

interface Indexed {
  passage: Passage;
  tf: Map<string, number>;
  length: number;
}

interface Index {
  docs: Indexed[];
  df: Map<string, number>;
  avgLength: number;
}

const indexCache = new WeakMap<readonly Passage[], Index>();

function buildIndex(passages: readonly Passage[]): Index {
  const df = new Map<string, number>();
  let total = 0;
  const docs = passages.map(passage => {
    const tokens = [...tokenize(passage.title), ...tokenize(passage.title), ...tokenize(passage.text)];
    const tf = new Map<string, number>();
    for (const token of tokens) tf.set(token, (tf.get(token) ?? 0) + 1);
    for (const token of tf.keys()) df.set(token, (df.get(token) ?? 0) + 1);
    total += tokens.length;
    return { passage, tf, length: tokens.length };
  });
  return { docs, df, avgLength: docs.length ? total / docs.length : 0 };
}

export function searchPassages(query: string, passages: readonly Passage[], limit = 3): Hit[] {
  const terms = [...new Set(tokenize(query))];
  if (!terms.length || !passages.length) return [];
  let index = indexCache.get(passages);
  if (!index) {
    index = buildIndex(passages);
    indexCache.set(passages, index);
  }
  const n = index.docs.length;
  const needed = Math.max(1, Math.ceil(terms.length / 2));
  const hits: Hit[] = [];
  for (const doc of index.docs) {
    let score = 0;
    let matched = 0;
    for (const term of terms) {
      const freq = doc.tf.get(term);
      if (!freq) continue;
      matched += 1;
      const df = index.df.get(term) ?? 0;
      const idf = Math.log(1 + (n - df + 0.5) / (df + 0.5));
      score += idf * ((freq * (K1 + 1)) / (freq + K1 * (1 - B + B * (doc.length / (index.avgLength || 1)))));
    }
    if (matched >= needed && score > 0) hits.push({ passage: doc.passage, score });
  }
  return hits.sort((a, b) => b.score - a.score).slice(0, limit);
}
