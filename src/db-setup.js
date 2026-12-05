import pg from 'pg';
import { assertDatabaseConfigured, config } from './config.js';
import { pool } from './db.js';
import { runMigrations } from './migrate.js';
import {
  connectionStringWithDatabase,
  databaseNameFromUrl,
  isMissingDatabaseError,
  quoteIdentifier,
} from './lib/db.js';

const MAINTENANCE_DATABASES = ['postgres', 'template1'];
const CONNECT_RETRIES = 10;
const CONNECT_RETRY_DELAY_MS = 500;

/** 解析当前配置要连接的目标数据库名 */
export function resolveTargetDatabase() {
  if (config.databaseUrl) {
    return {
      name: databaseNameFromUrl(config.databaseUrl),
      source: 'DATABASE_URL',
    };
  }

  const name = process.env.PGDATABASE?.trim();
  if (!name) {
    throw new Error(
      '使用 PG* 变量时请设置 PGDATABASE，自动建库需要知道目标数据库名；'
      + '也可以改用 DATABASE_URL。',
    );
  }

  return { name, source: 'PGDATABASE' };
}

/** 构造连接到指定数据库的 pg Client 配置 */
function clientConfigFor(databaseName) {
  if (config.databaseUrl) {
    return {
      connectionString: connectionStringWithDatabase(config.databaseUrl, databaseName),
      ssl: config.dbSsl ? { rejectUnauthorized: false } : undefined,
    };
  }

  return {
    host: process.env.PGHOST?.trim() || undefined,
    port: process.env.PGPORT?.trim() ? Number(process.env.PGPORT) : undefined,
    user: process.env.PGUSER?.trim() || undefined,
    password: process.env.PGPASSWORD || undefined,
    database: databaseName,
    ssl: config.dbSsl ? { rejectUnauthorized: false } : undefined,
  };
}

async function connectClient(clientConfig) {
  const client = new pg.Client(clientConfig);
  try {
    await client.connect();
    return client;
  } catch (err) {
    await client.end().catch(() => {});
    throw err;
  }
}

async function createDatabase(databaseName, logger) {
  let lastError;

  for (const maintenanceDatabase of MAINTENANCE_DATABASES) {
    let client;
    try {
      client = await connectClient(clientConfigFor(maintenanceDatabase));
      await client.query(`create database ${quoteIdentifier(databaseName)}`);
      logger.log(`已自动创建数据库 ${databaseName}`);
      return true;
    } catch (err) {
      // 另一个实例可能刚好创建成功
      if (err.code === '42P04') {
        logger.log(`数据库 ${databaseName} 已由其他实例创建`);
        return false;
      }

      lastError = err;

      // 没有 CREATEDB 权限时，换维护库也没有意义
      if (err.code === '42501') break;
    } finally {
      if (client) await client.end().catch(() => {});
    }
  }

  if (lastError?.code === '42501') {
    const error = new Error(
      `数据库 ${databaseName} 不存在，且当前账号没有创建数据库的权限。`,
    );
    error.cause = lastError;
    error.hint = `请用管理员账号执行 CREATE DATABASE ${quoteIdentifier(databaseName)};，`
      + '或把 DATABASE_URL 指向已有数据库。';
    throw error;
  }

  const error = new Error(`数据库 ${databaseName} 不存在，自动创建失败。`);
  error.cause = lastError;
  error.hint = '请确认 PostgreSQL 已启动，并且可以连接 postgres 或 template1；'
    + '也可以手动创建数据库后重试。';
  throw error;
}

async function waitForDatabase() {
  let lastError;

  for (let attempt = 0; attempt < CONNECT_RETRIES; attempt += 1) {
    try {
      await pool.query('select 1');
      return;
    } catch (err) {
      lastError = err;
      await new Promise((resolve) => setTimeout(resolve, CONNECT_RETRY_DELAY_MS));
    }
  }

  throw lastError;
}

/**
 * 检查目标数据库是否存在；不存在时连接到 postgres/template1 自动创建。
 * 返回 { database, created }。
 */
export async function ensureDatabase({ logger = console } = {}) {
  assertDatabaseConfigured();
  const target = resolveTargetDatabase();

  try {
    await pool.query('select 1');
    return { database: target.name, created: false };
  } catch (err) {
    if (!isMissingDatabaseError(err)) throw err;
  }

  logger.log(`数据库 ${target.name} 不存在，正在自动创建…`);
  const created = await createDatabase(target.name, logger);
  await waitForDatabase();

  return { database: target.name, created };
}

/**
 * 服务启动前的完整数据库初始化：
 * 1. 目标库不存在则自动创建
 * 2. 创建 schema_migrations 并执行全部未应用迁移
 */
export async function initializeDatabase({ logger = console } = {}) {
  const result = await ensureDatabase({ logger });
  await runMigrations({ logger });
  return result;
}
