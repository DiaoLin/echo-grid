import test from 'node:test';
import assert from 'node:assert/strict';

import {
  connectionStringWithDatabase,
  databaseNameFromUrl,
  isMissingDatabaseError,
  quoteIdentifier,
} from '../src/lib/db.js';

test('databaseNameFromUrl 提取并解码数据库名', () => {
  assert.equal(databaseNameFromUrl('postgres://u:p@h:5432/echogrid'), 'echogrid');
  assert.equal(databaseNameFromUrl('postgres://u:p@h:5432/echo%20grid'), 'echo grid');
});

test('databaseNameFromUrl 拒绝无效连接串、缺少数据库名和错误编码', () => {
  assert.throws(() => databaseNameFromUrl('not a url'), /不是有效/);
  assert.throws(() => databaseNameFromUrl('postgres://u:p@h:5432/'), /缺少数据库名/);
  assert.throws(() => databaseNameFromUrl('postgres://u:p@h:5432/%E0%A4%A'), /编码无效/);
});

test('connectionStringWithDatabase 保留 SSL 参数并替换数据库名', () => {
  const result = connectionStringWithDatabase(
    'postgres://u:p@h:5432/echogrid?sslmode=require',
    'postgres',
  );
  const url = new URL(result);

  assert.equal(url.hostname, 'h');
  assert.equal(url.pathname, '/postgres');
  assert.equal(url.searchParams.get('sslmode'), 'require');
});

test('quoteIdentifier 转义双引号', () => {
  assert.equal(quoteIdentifier('echo"grid'), '"echo""grid"');
});

test('isMissingDatabaseError 只识别 PostgreSQL 的 3D000', () => {
  assert.equal(isMissingDatabaseError({ code: '3D000' }), true);
  assert.equal(isMissingDatabaseError({ code: '28P01' }), false);
  assert.equal(isMissingDatabaseError(null), false);
});
