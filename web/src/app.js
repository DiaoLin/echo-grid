import fs from 'node:fs';
import path from 'node:path';
import cors from 'cors';
import express from 'express';
import { config, firmwareDir, publicDir } from './config.js';
import { getFirmwareByFilename } from './lib/firmware-store.js';
import apiRouter from './routes/index.js';
import ttsRouter from './routes/tts.js';
import { errorHandler } from './middleware/error.js';
import { requestLogger } from './middleware/logger.js';

export function createApp() {
  const app = express();

  app.disable('x-powered-by');
  app.set('trust proxy', 1);

  app.use(cors({
    origin: config.corsOrigins.includes('*') ? '*' : config.corsOrigins,
  }));
  app.use(express.json({ limit: '1mb' }));
  app.use(requestLogger);

  // OpenAI 兼容路径，方便 ESP32 / 第三方客户端直接调用
  app.use('/v1/audio/speech', ttsRouter);

  app.use('/api', apiRouter);

  // 设备屏幕二维码使用短链接 /p?t=...&o=...，跳转到完整配网页并保留参数。
  app.get('/p', (req, res) => {
    const index = req.originalUrl.indexOf('?');
    const query = index >= 0 ? req.originalUrl.slice(index) : '';
    res.redirect(302, `/provision.html${query}`);
  });

  // OTA 固件：上传的固件只存在进程内存里（容器无可写卷），按文件名提供下载。
  app.get('/firmware/:filename', (req, res) => {
    const entry = getFirmwareByFilename(path.basename(req.params.filename));
    if (!entry) {
      return res.status(404).json({
        error: { code: 'FIRMWARE_NOT_FOUND', message: '固件文件不存在' },
      });
    }
    res.type('application/octet-stream');
    res.set('Content-Length', String(entry.data.length));
    return res.send(entry.data);
  });

  // 磁盘上的 OTA 固件目录：web/firmware（不放入 public，避免被当普通前端资源）。
  app.use('/firmware', express.static(firmwareDir, {
    fallthrough: true,
    maxAge: '5m',
  }));
  app.use('/firmware', (req, res) => {
    res.status(404).json({
      error: { code: 'FIRMWARE_NOT_FOUND', message: '固件文件不存在' },
    });
  });

  // 前端静态文件统一放在 web/public
  app.use(express.static(publicDir, { index: 'index.html' }));

  // 前端尚未部署时，根路径返回接口说明；部署后自动返回 index.html
  app.use((req, res, next) => {
    if (req.method !== 'GET' && req.method !== 'HEAD') return next();

    const indexFile = path.join(publicDir, 'index.html');
    if (fs.existsSync(indexFile)) {
      return res.sendFile(indexFile);
    }

    if (req.path === '/') {
      return res.json({
        name: 'EchoGrid API',
        message: '后端已启动。前端文件放入 web/public 后即可访问。',
        api: '/api',
        health: '/api/health',
      });
    }

    return res.status(404).json({
      error: {
        code: 'NOT_FOUND',
        message: '前端尚未部署：请将网页文件放入 web/public（例如 index.html）。',
      },
    });
  });

  app.use(errorHandler);

  return app;
}
