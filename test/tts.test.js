import test from 'node:test';
import assert from 'node:assert/strict';

import { ValidationError } from '../src/lib/errors.js';
import {
  buildSsml,
  escapeXml,
  formatPitch,
  formatRate,
  formatVolume,
  normalizeTtsOptions,
  parseBreakMarker,
  resolveAudioFormat,
  signEndpointRequest,
  splitText,
  wrapWav,
} from '../src/lib/tts.js';

test('normalizeTtsOptions 返回默认 MP3 配置', () => {
  const options = normalizeTtsOptions({ input: '你好' });

  assert.equal(options.text, '你好');
  assert.equal(options.voice, 'zh-CN-XiaoxiaoNeural');
  assert.equal(options.format, 'mp3');
  assert.equal(options.sampleRate, 24000);
  assert.equal(options.contentType, 'audio/mpeg');
  assert.equal(options.wrapWav, false);
});

test('normalizeTtsOptions 为 ESP32 返回 16kHz PCM 配置', () => {
  const options = normalizeTtsOptions({
    input: '你好',
    format: 'pcm',
    sample_rate: '16000',
  });

  assert.equal(options.format, 'pcm');
  assert.equal(options.sampleRate, 16000);
  assert.equal(options.outputFormat, 'raw-16khz-16bit-mono-pcm');
  assert.equal(options.contentType, 'audio/L16; rate=16000; channels=1');
  assert.equal(options.encoding, 'pcm_s16le');
});

test('normalizeTtsOptions 为 WAV 使用单次封装', () => {
  const options = normalizeTtsOptions({
    input: '你好',
    response_format: 'wav',
    sample_rate: 24000,
  });

  assert.equal(options.format, 'wav');
  assert.equal(options.sampleRate, 24000);
  assert.equal(options.outputFormat, 'raw-24khz-16bit-mono-pcm');
  assert.equal(options.wrapWav, true);
});

test('normalizeTtsOptions 校验文本、voice、style 和采样率', () => {
  assert.throws(() => normalizeTtsOptions({ input: '   ' }), ValidationError);
  assert.throws(
    () => normalizeTtsOptions({ input: '你好', voice: '<bad>' }),
    ValidationError,
  );
  assert.throws(
    () => normalizeTtsOptions({ input: '你好', style: 'unknown' }),
    ValidationError,
  );
  assert.throws(
    () => normalizeTtsOptions({ input: '你好', format: 'pcm', sample_rate: 22050 }),
    ValidationError,
  );
});

test('resolveAudioFormat 支持 8k、16k、24k、48k PCM', () => {
  assert.equal(resolveAudioFormat('pcm', 8000).outputFormat, 'raw-8khz-16bit-mono-pcm');
  assert.equal(resolveAudioFormat('pcm', 16000).outputFormat, 'raw-16khz-16bit-mono-pcm');
  assert.equal(resolveAudioFormat('pcm', 24000).outputFormat, 'raw-24khz-16bit-mono-pcm');
  assert.equal(resolveAudioFormat('pcm', 48000).outputFormat, 'raw-48khz-16bit-mono-pcm');
});

test('formatRate / formatPitch / formatVolume 输出 SSML 值', () => {
  assert.equal(formatRate(1), '+0%');
  assert.equal(formatRate(1.5), '+50%');
  assert.equal(formatRate(0.75), '-25%');
  assert.equal(formatPitch(25), '+25Hz');
  assert.equal(formatPitch(-25), '-25Hz');
  assert.equal(formatVolume(0), '+0%');
  assert.equal(formatVolume(-0.5), '-50%');
});

test('escapeXml 转义 SSML 特殊字符并移除控制字符', () => {
  assert.equal(
    escapeXml('A & B < C > D "E" \'F\'\u0001'),
    'A &amp; B &lt; C &gt; D &quot;E&quot; &apos;F&apos;',
  );
});

test('buildSsml 包含语音、风格、语速和停顿', () => {
  const ssml = buildSsml({
    text: '<你好>',
    voice: 'zh-CN-XiaoxiaoNeural',
    rate: '+50%',
    pitch: '+25Hz',
    volume: '+0%',
    style: 'cheerful',
    breakMs: 500,
  });

  assert.match(ssml, /voice name="zh-CN-XiaoxiaoNeural"/);
  assert.match(ssml, /style="cheerful"/);
  assert.match(ssml, /rate="\+50%"/);
  assert.match(ssml, /&lt;你好&gt;/);
  assert.match(ssml, /<break time="500ms" \/>/);
});

test('parseBreakMarker 提取行尾停顿', () => {
  assert.deepEqual(parseBreakMarker('你好[500]'), { text: '你好', breakMs: 500 });
  assert.deepEqual(parseBreakMarker('你好'), { text: '你好', breakMs: 0 });
});

test('splitText 保留段落并按最大长度切分', () => {
  const chunks = splitText(`第一段\n第二段\n${'很长的句子。'.repeat(500)}`);
  assert.ok(chunks.length > 1);
  assert.ok(chunks.every((chunk) => chunk.length <= 2000));
  assert.equal(chunks[0], '第一段\n第二段');
});

test('splitText 保留行尾停顿标记', () => {
  const chunks = splitText('第一段[500]\n第二段');
  assert.equal(chunks[0], '第一段[500]');
  assert.equal(chunks[1], '第二段');
});

test('wrapWav 生成标准 16-bit 单声道 PCM WAV 头', () => {
  const pcm = Buffer.alloc(3200);
  const wav = wrapWav(pcm, 16000);

  assert.equal(wav.subarray(0, 4).toString(), 'RIFF');
  assert.equal(wav.readUInt32LE(4), 36 + pcm.length);
  assert.equal(wav.subarray(8, 12).toString(), 'WAVE');
  assert.equal(wav.readUInt16LE(20), 1);
  assert.equal(wav.readUInt16LE(22), 1);
  assert.equal(wav.readUInt32LE(24), 16000);
  assert.equal(wav.readUInt32LE(28), 32000);
  assert.equal(wav.readUInt16LE(32), 2);
  assert.equal(wav.readUInt16LE(34), 16);
  assert.equal(wav.subarray(36, 40).toString(), 'data');
  assert.equal(wav.readUInt32LE(40), pcm.length);
});

test('signEndpointRequest 生成 MSTranslator 签名头', () => {
  const signature = signEndpointRequest(
    'https://dev.microsofttranslator.com/apps/endpoint?api-version=1.0',
  );

  assert.match(
    signature,
    /^MSTranslatorAndroidApp::[A-Za-z0-9+/=]+::.+::[a-f0-9]{32}$/,
  );
});
