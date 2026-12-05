/** PostgreSQL 目标数据库不存在时返回的错误码 */
export const MISSING_DATABASE_CODE = '3D000';

export function isMissingDatabaseError(err) {
  return err?.code === MISSING_DATABASE_CODE;
}

/** 安全地把数据库名包成 SQL 标识符 */
export function quoteIdentifier(value) {
  return `"${String(value).replaceAll('"', '""')}"`;
}

/** 从 DATABASE_URL 中取出数据库名，支持 URL 编码 */
export function databaseNameFromUrl(connectionString) {
  let url;
  try {
    url = new URL(connectionString);
  } catch {
    throw new Error('DATABASE_URL 不是有效的 PostgreSQL 连接串');
  }

  const raw = url.pathname.replace(/^\/+/, '');
  if (!raw) {
    throw new Error('DATABASE_URL 缺少数据库名，应形如 postgres://user:pass@host:5432/echogrid');
  }

  try {
    return decodeURIComponent(raw);
  } catch {
    throw new Error('DATABASE_URL 中的数据库名编码无效');
  }
}

/** 保留连接串中的主机、账号、SSL 参数，只替换数据库名 */
export function connectionStringWithDatabase(connectionString, databaseName) {
  const url = new URL(connectionString);
  url.pathname = `/${encodeURIComponent(databaseName)}`;
  return url.toString();
}
