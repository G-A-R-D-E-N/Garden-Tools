import { defineCollection } from 'astro:content';
import { glob } from 'astro/loaders';
import { z } from 'astro/zod';

const guides = defineCollection({
  loader: glob({ pattern: '**/*.md', base: './src/content/guides' }),
  schema: z.object({
    title: z.string(),
    description: z.string(),
    section: z.enum(['Start here', 'Plugins', 'Assets', 'Automation']),
    order: z.number(),
    status: z.enum(['ready', 'planned']).default('ready'),
    app: z.string().optional(),
  }),
});

export const collections = { guides };
