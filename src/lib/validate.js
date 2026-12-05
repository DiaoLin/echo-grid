import { ValidationError } from './errors.js';
import { inferPeriod, parseMeasuredAt, parsePeriod } from './time.js';

const POINT_ID_PATTERN = /^[A-Za-z0-9_-]+$/;

function normalizeText(value, field, { max, pattern } = {}) {
  if (typeof value !== 'string') {
    throw new ValidationError(`${field} 必须是字符串`);
  }

  const text = value.trim();
  if (!text) {
    throw new ValidationError(`${field} 不能为空`);
  }
  if (max && text.length > max) {
    throw new ValidationError(`${field} 最长 ${max} 个字符`);
  }
  if (pattern && !pattern.test(text)) {
    throw new ValidationError(`${field} 只能包含字母、数字、下划线和短横线`);
  }
  return text;
}

function normalizeNumber(value, field, { min, max, optional = false } = {}) {
  if (value === undefined || value === null || (typeof value === 'string' && value.trim() === '')) {
    if (optional) return null;
    throw new ValidationError(`${field} 不能为空`);
  }

  const number = typeof value === 'string' ? Number(value) : value;
  if (typeof number !== 'number' || !Number.isFinite(number)) {
    throw new ValidationError(`${field} 必须是数字`);
  }
  if (number < min || number > max) {
    throw new ValidationError(`${field} 必须在 ${min}—${max} 之间`);
  }
  return Math.round(number * 10) / 10;
}

/** 校验单条读数，字段与 README 的 JSON 格式一致 */
export function validateReading(input, index) {
  const prefix = index === undefined ? '' : `第 ${index + 1} 条：`;

  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    throw new ValidationError(`${prefix}数据必须是 JSON 对象`);
  }

  const pointId = normalizeText(input.point_id, `${prefix}point_id`, {
    max: 32,
    pattern: POINT_ID_PATTERN,
  });
  const location = normalizeText(input.location, `${prefix}location`, { max: 128 });
  const db = normalizeNumber(input.db, `${prefix}db`, { min: 0, max: 200 });
  const measuredAt = parseMeasuredAt(input.time, `${prefix}time`);

  const period = input.period === undefined || input.period === null || input.period === ''
    ? inferPeriod(measuredAt)
    : parsePeriod(input.period, `${prefix}period`);

  const pressure = normalizeNumber(input.pressure, `${prefix}pressure`, {
    min: 300,
    max: 1100,
    optional: true,
  });
  const temperature = normalizeNumber(input.temperature, `${prefix}temperature`, {
    min: -40,
    max: 85,
    optional: true,
  });
  const humidity = normalizeNumber(input.humidity, `${prefix}humidity`, {
    min: 0,
    max: 100,
    optional: true,
  });

  return {
    point_id: pointId,
    location,
    db,
    measured_at: measuredAt,
    period,
    pressure,
    temperature,
    humidity,
  };
}

/** 批量上报：请求体为数组，或 { "readings": [...] } */
export function validateBatch(body) {
  const list = Array.isArray(body) ? body : body?.readings;

  if (!Array.isArray(list)) {
    throw new ValidationError('请求体应为数组，或 {"readings": [...]}');
  }
  if (list.length === 0) {
    throw new ValidationError('批量上报不能为空');
  }
  if (list.length > 1000) {
    throw new ValidationError('单次最多上报 1000 条');
  }

  return list.map((item, index) => validateReading(item, index));
}
