export const parsed = <T extends { error?: string }>(raw: string | object): T => {
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as T;
  if (value.error) throw new Error(value.error);
  return value;
};

export const fixed = (value: number | null) => (value === null ? '-' : value.toFixed(3));
