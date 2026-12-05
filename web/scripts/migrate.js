#!/usr/bin/env node
import { initializeDatabase } from '../src/db-setup.js';
import { pool } from '../src/db.js';

async function main() {
  await initializeDatabase();
}

main()
  .catch((err) => {
    console.error('数据库初始化失败：', err.message);
    if (err.hint) console.error(`提示：${err.hint}`);
    process.exitCode = 1;
  })
  .finally(async () => {
    await pool.end().catch(() => {});
  });
