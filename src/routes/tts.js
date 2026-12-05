import { Router } from 'express';
import multer from 'multer';

import { HttpError, ValidationError } from '../lib/errors.js';
import {
  MAX_TEXT_LENGTH,
  normalizeTtsOptions,
  synthesizeSpeech,
} from '../lib/tts.js';

const router = Router();

const upload = multer({
  storage: multer.memoryStorage(),
  limits: {
    fileSize: 500 * 1024,
    files: 1,
    fields: 20,
    fieldSize: 20 * 1024,
    parts: 25,
  },
});

function parseUpload(req, res, next) {
  upload.single('file')(req, res, (err) => {
    if (!err) return next();

    if (err instanceof multer.MulterError) {
      if (err.code === 'LIMIT_FILE_SIZE') {
        return next(new ValidationError('文件大小超过限制（最大 500KB）'));
      }
      return next(new ValidationError(`文件上传失败：${err.message}`));
    }

    return next(err);
  });
}

function readUploadedFile(file) {
  if (!file) return null;

  const filename = String(file.originalname || '').toLowerCase();
  const mimetype = String(file.mimetype || '').toLowerCase();
  const isText = mimetype.startsWith('text/') || filename.endsWith('.txt');

  if (!isText) {
    throw new ValidationError('不支持的文件类型，请上传 txt 文件');
  }

  const text = file.buffer.toString('utf8').replace(/^\uFEFF/, '');
  if (!text.trim()) {
    throw new ValidationError('文件内容为空');
  }
  if (text.length > MAX_TEXT_LENGTH) {
    throw new ValidationError(`文本内容过长（最大 ${MAX_TEXT_LENGTH} 字符）`);
  }

  return text;
}

router.post('/', parseUpload, async (req, res, next) => {
  try {
    const body = { ...(req.body || {}) };
    const uploadedText = readUploadedFile(req.file);

    if (uploadedText !== null) {
      body.input = uploadedText;
    }
    if (body.input === undefined && body.text === undefined) {
      throw new ValidationError('缺少 input 字段，或上传一个 txt 文件');
    }

    const options = normalizeTtsOptions(body);
    const result = await synthesizeSpeech(options);

    res.status(200);
    res.set({
      'Content-Type': result.contentType,
      'Content-Length': String(result.audio.length),
      'Cache-Control': 'no-store',
      'Content-Disposition': `inline; filename="speech.${result.extension}"`,
      'X-Audio-Format': result.format,
      'X-Audio-Sample-Rate': String(result.sampleRate),
      'X-Audio-Channels': '1',
      'X-Audio-Encoding': result.encoding,
    });
    if (result.format !== 'mp3') {
      res.set('X-Audio-Bits-Per-Sample', '16');
    }

    return res.send(result.audio);
  } catch (err) {
    if (err instanceof HttpError) return next(err);

    console.error('TTS 合成失败：', err);
    return next(new HttpError(
      502,
      'TTS_UPSTREAM_ERROR',
      '语音合成服务暂时不可用，请稍后重试',
    ));
  }
});

export default router;
