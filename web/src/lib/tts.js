import { createHmac, randomUUID } from 'node:crypto';

import { ValidationError } from './errors.js';

const TOKEN_ENDPOINT = 'https://dev.microsofttranslator.com/apps/endpoint?api-version=1.0';
const TOKEN_REFRESH_BEFORE_EXPIRY_SECONDS = 3 * 60;
const TOKEN_SIGNING_KEY = Buffer.from(
  'oik6PdDdMnOXemTbwvMn9de/h9lFnfBaCWbGMMZqqoSaQaqUOqjVGm5NqsmjcBI1x+sS9ugjB55HEJWRiFXYFw==',
  'base64',
);

const MAX_TEXT_LENGTH = 10_000;
const MAX_CHUNK_LENGTH = 2_000;
const DEFAULT_VOICE = 'zh-CN-XiaoxiaoNeural';
const VOICE_PATTERN = /^[a-z]{2,3}-[a-z]{2,4}-[a-z0-9]+Neural$/i;

export const TTS_STYLES = [
  'general',
  'assistant',
  'chat',
  'customerservice',
  'newscast',
  'affectionate',
  'calm',
  'cheerful',
  'gentle',
  'lyrical',
  'serious',
];

const STYLE_SET = new Set(TTS_STYLES);

const FORMAT_ALIASES = new Map([
  ['mp3', 'mp3'],
  ['mpeg', 'mp3'],
  ['audio/mpeg', 'mp3'],
  ['pcm', 'pcm'],
  ['pcm16', 'pcm'],
  ['s16le', 'pcm'],
  ['audio/l16', 'pcm'],
  ['audio/pcm', 'pcm'],
  ['wav', 'wav'],
  ['wave', 'wav'],
  ['riff', 'wav'],
  ['audio/wav', 'wav'],
]);

const MP3_FORMATS = new Map([
  [16000, 'audio-16khz-32kbitrate-mono-mp3'],
  [24000, 'audio-24khz-48kbitrate-mono-mp3'],
  [48000, 'audio-48khz-192kbitrate-mono-mp3'],
]);

const PCM_FORMATS = new Map([
  [8000, 'raw-8khz-16bit-mono-pcm'],
  [16000, 'raw-16khz-16bit-mono-pcm'],
  [24000, 'raw-24khz-16bit-mono-pcm'],
  [48000, 'raw-48khz-16bit-mono-pcm'],
]);

let tokenInfo = {
  region: null,
  token: null,
  expiredAt: null,
};

function dateFormat() {
  return `${new Date().toUTCString().replace(/GMT/, '').trim()} GMT`;
}

export function signEndpointRequest(urlString) {
  const url = urlString.split('://')[1];
  const encodedUrl = encodeURIComponent(url);
  const requestId = randomUUID().replace(/-/g, '');
  const formattedDate = dateFormat();
  const bytesToSign = `MSTranslatorAndroidApp${encodedUrl}${formattedDate}${requestId}`.toLowerCase();
  const signature = createHmac('sha256', TOKEN_SIGNING_KEY)
    .update(bytesToSign)
    .digest('base64');

  return `MSTranslatorAndroidApp::${signature}::${formattedDate}::${requestId}`;
}

async function getEndpoint({ force = false } = {}) {
  const now = Date.now() / 1000;
  const stillValid = tokenInfo.token
    && tokenInfo.expiredAt
    && now < tokenInfo.expiredAt - TOKEN_REFRESH_BEFORE_EXPIRY_SECONDS;

  if (!force && stillValid) return tokenInfo;

  const response = await fetch(TOKEN_ENDPOINT, {
    method: 'POST',
    headers: {
      'Accept-Language': 'zh-Hans',
      'X-ClientVersion': '4.0.530a 5fe1dc6c',
      'X-UserId': '0f04d16a175c411e',
      'X-HomeGeographicRegion': 'zh-Hans-CN',
      'X-ClientTraceId': randomUUID().replace(/-/g, ''),
      'X-MT-Signature': signEndpointRequest(TOKEN_ENDPOINT),
      'User-Agent': 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/127.0.0.0 Safari/537.36 Edg/127.0.0.0',
      'Content-Type': 'application/json; charset=utf-8',
      'Content-Length': '0',
      'Accept-Encoding': 'gzip',
    },
    signal: AbortSignal.timeout(15_000),
  });

  if (!response.ok) {
    throw new Error(`获取 TTS 访问令牌失败：HTTP ${response.status}`);
  }

  const data = await response.json();
  if (!data?.t || !data?.r) {
    throw new Error('获取 TTS 访问令牌失败：响应缺少 token 或 region');
  }

  const payload = JSON.parse(Buffer.from(data.t.split('.')[1], 'base64url').toString('utf8'));
  tokenInfo = {
    region: data.r,
    token: data.t,
    expiredAt: payload.exp,
  };

  return tokenInfo;
}

function invalidateEndpoint() {
  tokenInfo = { region: null, token: null, expiredAt: null };
}

function readNumber(value, fallback, min, max, field) {
  if (value === undefined || value === null || value === '') return fallback;

  const number = Number(value);
  if (!Number.isFinite(number)) {
    throw new ValidationError(`${field} 必须是数字`);
  }
  if (number < min || number > max) {
    throw new ValidationError(`${field} 必须在 ${min}—${max} 之间`);
  }
  return number;
}

function readSampleRate(value, fallback) {
  if (value === undefined || value === null || value === '') return fallback;

  const sampleRate = Number(value);
  if (!Number.isInteger(sampleRate)) {
    throw new ValidationError('sample_rate 必须是整数');
  }
  return sampleRate;
}

export function normalizeFormat(value) {
  if (value === undefined || value === null || value === '') return 'mp3';

  const key = String(value).trim().toLowerCase();
  const format = FORMAT_ALIASES.get(key);
  if (!format) {
    throw new ValidationError('format 只支持 mp3、pcm 或 wav');
  }
  return format;
}

export function resolveAudioFormat(format, sampleRate) {
  if (format === 'mp3') {
    const rate = sampleRate ?? 24000;
    const outputFormat = MP3_FORMATS.get(rate);
    if (!outputFormat) {
      throw new ValidationError('MP3 采样率只支持 16000、24000 或 48000');
    }
    return {
      format,
      sampleRate: rate,
      outputFormat,
      contentType: 'audio/mpeg',
      extension: 'mp3',
      encoding: 'mp3',
      wrapWav: false,
    };
  }

  const rate = sampleRate ?? 16000;
  const pcmFormat = PCM_FORMATS.get(rate);
  if (!pcmFormat) {
    throw new ValidationError('PCM / WAV 采样率只支持 8000、16000、24000 或 48000');
  }

  if (format === 'wav') {
    return {
      format,
      sampleRate: rate,
      // 逐段请求 raw PCM，最后只加一个 WAV 头，避免拼接出多个 RIFF 头
      outputFormat: pcmFormat,
      contentType: 'audio/wav',
      extension: 'wav',
      encoding: 'pcm_s16le',
      wrapWav: true,
    };
  }

  return {
    format: 'pcm',
    sampleRate: rate,
    outputFormat: pcmFormat,
    contentType: `audio/L16; rate=${rate}; channels=1`,
    extension: 'pcm',
    encoding: 'pcm_s16le',
    wrapWav: false,
  };
}

export function normalizeTtsOptions(input = {}) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    throw new ValidationError('请求体必须是 JSON 对象');
  }

  const rawText = input.input ?? input.text;
  if (typeof rawText !== 'string') {
    throw new ValidationError('input 必须是字符串');
  }

  const text = rawText.trim();
  if (!text) {
    throw new ValidationError('input 不能为空');
  }
  if (text.length > MAX_TEXT_LENGTH) {
    throw new ValidationError(`input 最长 ${MAX_TEXT_LENGTH} 个字符`);
  }

  const voice = String(input.voice ?? DEFAULT_VOICE).trim();
  if (!VOICE_PATTERN.test(voice)) {
    throw new ValidationError('voice 格式不正确，例如 zh-CN-XiaoxiaoNeural');
  }

  const style = String(input.style ?? 'general').trim().toLowerCase();
  if (!STYLE_SET.has(style)) {
    throw new ValidationError(`style 只支持：${TTS_STYLES.join(', ')}`);
  }

  const speed = readNumber(input.speed, 1, 0.5, 2, 'speed');
  const pitch = readNumber(input.pitch, 0, -100, 100, 'pitch');
  const volume = readNumber(input.volume, 0, -1, 1, 'volume');
  const format = normalizeFormat(input.response_format ?? input.format);
  const defaultSampleRate = format === 'mp3' ? 24000 : 16000;
  const sampleRate = readSampleRate(input.sample_rate ?? input.sampleRate, defaultSampleRate);

  return {
    text,
    voice,
    style,
    speed,
    pitch,
    volume,
    ...resolveAudioFormat(format, sampleRate),
  };
}

export function escapeXml(value) {
  return String(value)
    .replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F]/g, '')
    .replace(/[<>&'"]/g, (character) => ({
      '<': '&lt;',
      '>': '&gt;',
      '&': '&amp;',
      "'": '&apos;',
      '"': '&quot;',
    }[character]));
}

export function formatRate(speed) {
  const percent = Math.round((speed - 1) * 100);
  return percent >= 0 ? `+${percent}%` : `${percent}%`;
}

export function formatPitch(pitch) {
  const hertz = Math.round(pitch);
  return hertz >= 0 ? `+${hertz}Hz` : `${hertz}Hz`;
}

export function formatVolume(volume) {
  const percent = Math.round(volume * 100);
  return percent >= 0 ? `+${percent}%` : `${percent}%`;
}

export function parseBreakMarker(value) {
  const text = String(value);
  const match = /\[(\d+)\]\s*$/.exec(text);
  if (!match) return { text: text.trim(), breakMs: 0 };

  return {
    text: text.slice(0, match.index).trim(),
    breakMs: Math.min(Number.parseInt(match[1], 10), 10_000),
  };
}

function findSplitIndex(text, maxLength) {
  if (text.length <= maxLength) return text.length;

  const window = text.slice(0, maxLength);
  let lastPunctuation = -1;
  for (const match of window.matchAll(/[。！？!?；;，,、\s]/g)) {
    if (match.index > 0) lastPunctuation = match.index + 1;
  }

  let cut = lastPunctuation >= Math.floor(maxLength / 2) ? lastPunctuation : maxLength;
  const previousCode = text.charCodeAt(cut - 1);
  if (previousCode >= 0xD800 && previousCode <= 0xDBFF) cut -= 1;
  return Math.max(1, cut);
}

function splitLongLine(line, maxLength) {
  const parts = [];
  let remaining = line;

  while (remaining.length > maxLength) {
    const cut = findSplitIndex(remaining, maxLength);
    const part = remaining.slice(0, cut).trim();
    if (part) parts.push(part);
    remaining = remaining.slice(cut).trimStart();
  }

  if (remaining) parts.push(remaining);
  return parts;
}

export function splitText(value, maxLength = MAX_CHUNK_LENGTH) {
  const text = String(value).replace(/\r\n?/g, '\n').trim();
  if (!text) return [];

  const chunks = [];
  let current = '';

  const flush = () => {
    const chunk = current.trim();
    if (chunk) chunks.push(chunk);
    current = '';
  };

  for (const rawLine of text.split('\n')) {
    const line = rawLine.trim();
    if (!line) {
      flush();
      continue;
    }

    const marker = parseBreakMarker(line);
    if (marker.breakMs > 0) {
      flush();
      const parts = splitLongLine(marker.text, maxLength);
      if (parts.length > 0) {
        parts[parts.length - 1] = `${parts[parts.length - 1]}[${marker.breakMs}]`;
        chunks.push(...parts);
      }
      continue;
    }

    for (const part of splitLongLine(line, maxLength)) {
      if (!current) {
        current = part;
      } else if (current.length + 1 + part.length <= maxLength) {
        current += `\n${part}`;
      } else {
        flush();
        current = part;
      }

      if (current.length >= maxLength) flush();
    }
  }

  flush();
  return chunks;
}

export function buildSsml({
  text,
  voice,
  rate = '+0%',
  pitch = '+0Hz',
  volume = '+0%',
  style = 'general',
  breakMs = 0,
}) {
  const breakTag = breakMs > 0 ? `<break time="${Math.round(breakMs)}ms" />` : '';

  return `<speak xmlns="http://www.w3.org/2001/10/synthesis" xmlns:mstts="http://www.w3.org/2001/mstts" version="1.0" xml:lang="zh-CN"><voice name="${voice}"><mstts:express-as style="${style}" styledegree="2.0" role="default"><prosody rate="${rate}" pitch="${pitch}" volume="${volume}">${escapeXml(text)}</prosody></mstts:express-as>${breakTag}</voice></speak>`;
}

async function requestSpeechChunk(options, allowRetry = true) {
  const endpoint = await getEndpoint();
  const url = `https://${endpoint.region}.tts.speech.microsoft.com/cognitiveservices/v1`;

  let response;
  try {
    response = await fetch(url, {
      method: 'POST',
      headers: {
        Authorization: endpoint.token,
        'Content-Type': 'application/ssml+xml',
        'User-Agent': 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/127.0.0.0 Safari/537.36 Edg/127.0.0.0',
        'X-Microsoft-OutputFormat': options.outputFormat,
      },
      body: buildSsml(options),
      signal: AbortSignal.timeout(60_000),
    });
  } catch (err) {
    throw new Error(`连接 TTS 服务失败：${err.message}`);
  }

  if ((response.status === 401 || response.status === 403) && allowRetry) {
    invalidateEndpoint();
    return requestSpeechChunk(options, false);
  }

  if (!response.ok) {
    const errorText = await response.text();
    throw new Error(`TTS 服务返回 HTTP ${response.status}：${errorText.slice(0, 300)}`);
  }

  const audio = Buffer.from(await response.arrayBuffer());
  if (audio.length === 0) {
    throw new Error('TTS 服务返回了空音频');
  }
  return audio;
}

export function wrapWav(pcm, sampleRate) {
  const header = Buffer.alloc(44);
  const dataSize = pcm.length;
  const byteRate = sampleRate * 2;

  header.write('RIFF', 0);
  header.writeUInt32LE(36 + dataSize, 4);
  header.write('WAVE', 8);
  header.write('fmt ', 12);
  header.writeUInt32LE(16, 16);
  header.writeUInt16LE(1, 20);
  header.writeUInt16LE(1, 22);
  header.writeUInt32LE(sampleRate, 24);
  header.writeUInt32LE(byteRate, 28);
  header.writeUInt16LE(2, 32);
  header.writeUInt16LE(16, 34);
  header.write('data', 36);
  header.writeUInt32LE(dataSize, 40);

  return Buffer.concat([header, pcm]);
}

export async function synthesizeSpeech(options) {
  const chunks = splitText(options.text);
  if (chunks.length === 0) {
    throw new ValidationError('input 不能为空');
  }

  const audioChunks = [];
  for (const chunk of chunks) {
    const marker = parseBreakMarker(chunk);
    if (!marker.text) continue;

    const audio = await requestSpeechChunk({
      text: marker.text,
      voice: options.voice,
      rate: formatRate(options.speed),
      pitch: formatPitch(options.pitch),
      volume: formatVolume(options.volume),
      style: options.style,
      breakMs: marker.breakMs,
      outputFormat: options.outputFormat,
    });
    audioChunks.push(audio);
  }

  if (audioChunks.length === 0) {
    throw new Error('TTS 服务没有返回音频');
  }

  let audio = Buffer.concat(audioChunks);
  if (options.wrapWav) {
    audio = wrapWav(audio, options.sampleRate);
  }

  return {
    audio,
    contentType: options.contentType,
    extension: options.extension,
    format: options.format,
    sampleRate: options.sampleRate,
    encoding: options.encoding,
    chunks: audioChunks.length,
  };
}

export {
  DEFAULT_VOICE,
  MAX_TEXT_LENGTH,
  MAX_CHUNK_LENGTH,
  TOKEN_ENDPOINT,
};
