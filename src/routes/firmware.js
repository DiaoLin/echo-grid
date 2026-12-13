import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { Router } from 'express';
import multer from 'multer';
import { firmwareDir } from '../config.js';
import { HttpError, ValidationError } from '../lib/errors.js';
import { readManifest, updateManifestEntry } from '../lib/ota.js';
import { requireIngestToken } from '../middleware/auth.js';

const router = Router();

const MAX_FIRMWARE_BYTES = 8 * 1024 * 1024;
const upload = multer({
  storage: multer.memoryStorage(),
  limits: { fileSize: MAX_FIRMWARE_BYTES, files: 1 },
});

const CHANNEL_PATTERN = /^[A-Za-z0-9_-]{1,32}$/;
const VERSION_PATTERN = /^[A-Za-z0-9._-]{1,32}$/;

// 当前固件清单（各通道登记的版本）。
router.get('/', (req, res) => {
  res.json({ data: readManifest() });
});

// 上传固件并登记到指定 OTA 通道，随后在设备管理页下发。
router.post(
  '/upload',
  requireIngestToken,
  (req, res, next) => {
    upload.single('file')(req, res, (err) => {
      if (!err) return next();
      if (err.code === 'LIMIT_FILE_SIZE') {
        return next(new HttpError(413, 'FIRMWARE_TOO_LARGE', '固件不能超过 8MB'));
      }
      return next(err);
    });
  },
  (req, res, next) => {
    try {
      const file = req.file;
      if (!file || !file.buffer?.length) {
        throw new ValidationError('缺少固件文件（multipart 字段名 file）');
      }
      // ESP32 应用镜像以 0xE9 魔数开头，可挡掉误传的普通文件。
      if (file.buffer[0] !== 0xE9) {
        throw new ValidationError('不是有效的 ESP32 固件（缺少 0xE9 魔数）');
      }

      const channel = String(req.body.channel || 'stable').trim();
      if (!CHANNEL_PATTERN.test(channel)) {
        throw new ValidationError('channel 格式不正确');
      }
      const version = String(req.body.version || '').trim();
      if (!VERSION_PATTERN.test(version)) {
        throw new ValidationError('version 格式不正确（例如 0.2.0）');
      }
      const notes = req.body.notes ? String(req.body.notes).slice(0, 200) : null;

      const filename = `echogrid-${version}.bin`;
      fs.mkdirSync(firmwareDir, { recursive: true });
      fs.writeFileSync(path.join(firmwareDir, filename), file.buffer);

      const entry = {
        version,
        url: `/firmware/${filename}`,
        md5: crypto.createHash('md5').update(file.buffer).digest('hex'),
        size: file.buffer.length,
        ...(notes ? { notes } : {}),
      };
      updateManifestEntry(channel, entry);

      res.status(201).json({ data: { channel, ...entry } });
    } catch (err) {
      next(err);
    }
  },
);

export default router;
