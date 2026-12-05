export { createApp } from './app.js';
export {
  assertDatabaseConfigured,
  config,
  hasDatabaseConfig,
  publicDir,
  rootDir,
} from './config.js';
export { pool, query, withTransaction } from './db.js';
export { ensureDatabase, initializeDatabase } from './db-setup.js';
export { runMigrations } from './migrate.js';
export { default as apiRouter } from './routes/index.js';
export {
  normalizeTtsOptions,
  synthesizeSpeech,
} from './lib/tts.js';
