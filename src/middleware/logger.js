const SECRET_QUERY_KEYS = new Set(['t', 'o', 'oob', 'token']);

function redactUrl(originalUrl) {
  const index = originalUrl.indexOf('?');
  if (index < 0) return originalUrl;

  const pathname = originalUrl.slice(0, index);
  const params = new URLSearchParams(originalUrl.slice(index + 1));
  for (const key of SECRET_QUERY_KEYS) {
    if (params.has(key)) params.set(key, '***');
  }
  const query = params.toString();
  return query ? `${pathname}?${query}` : pathname;
}

export function requestLogger(req, res, next) {
  const startedAt = process.hrtime.bigint();

  res.on('finish', () => {
    const durationMs = Number(process.hrtime.bigint() - startedAt) / 1e6;
    console.log(
      `${req.method} ${redactUrl(req.originalUrl)} ${res.statusCode} ${durationMs.toFixed(1)}ms`,
    );
  });

  next();
}
