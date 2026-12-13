import fs from 'node:fs';
import path from 'node:path';
import { firmwareDir } from '../config.js';
import { getFirmwareByChannel } from './firmware-store.js';

const MANIFEST_FILE = path.join(firmwareDir, 'manifest.json');

export function readManifest() {
  try {
    const text = fs.readFileSync(MANIFEST_FILE, 'utf8');
    const data = JSON.parse(text);
    return data && typeof data === 'object' && !Array.isArray(data) ? data : {};
  } catch (err) {
    if (err.code !== 'ENOENT') {
      console.error('读取 OTA manifest 失败：', err.message);
    }
    return {};
  }
}

function channelEntry(manifest, channel) {
  if (manifest[channel]) return manifest[channel];
  if (manifest.channels && manifest.channels[channel]) return manifest.channels[channel];
  if (channel === 'stable' && manifest.latest) return manifest.latest;
  return null;
}

function localFileFor(url) {
  if (typeof url !== 'string') return null;
  if (url.startsWith('/firmware/')) {
    const file = path.join(firmwareDir, path.basename(url));
    return fs.existsSync(file) ? file : null;
  }
  if (!/^https?:\/\//i.test(url)) {
    const file = path.join(firmwareDir, path.basename(url));
    return fs.existsSync(file) ? file : null;
  }
  return null;
}

function absoluteUrl(url, req) {
  if (/^https?:\/\//i.test(url)) return url;
  const host = req.get('x-forwarded-host') || req.get('host');
  const base = `${req.protocol}://${host}`;
  return new URL(url, base).toString();
}

function normalizeEntry(entry, req) {
  if (!entry || typeof entry !== 'object' || !entry.url) return null;
  const localFile = localFileFor(entry.url);
  if (!/^https?:\/\//i.test(entry.url) && !localFile) return null;

  return {
    version: entry.version ?? null,
    url: absoluteUrl(entry.url, req),
    md5: entry.md5 ?? null,
    size: entry.size === null || entry.size === undefined ? null : Number(entry.size),
    notes: entry.notes ?? null,
  };
}

/** 返回某个通道的 OTA 信息：优先内存中上传的固件，其次 manifest.json。 */
export function getOtaEntry(channel, req) {
  const uploaded = getFirmwareByChannel(channel);
  if (uploaded) {
    return {
      version: uploaded.version,
      url: absoluteUrl(uploaded.url, req),
      md5: uploaded.md5,
      size: uploaded.size,
      notes: uploaded.notes,
    };
  }
  const manifest = readManifest();
  return normalizeEntry(channelEntry(manifest, channel), req);
}

/**
 * 设备应执行的 OTA：
 * 1. 后台手动下发的 target_url 优先；
 * 2. 否则读取 manifest 的通道版本；
 * 3. 版本与当前固件相同则不再下发，避免反复升级。
 */
export function resolveOtaForDevice(device, req) {
  if (device.target_url) {
    // 设备已经上报了目标版本（例如手动 OTA 成功后重启），不再重复下发。
    if (device.target_version && device.firmware_version
        && device.target_version === device.firmware_version) {
      return null;
    }
    return {
      version: device.target_version ?? null,
      url: absoluteUrl(device.target_url, req),
      md5: device.target_md5 ?? null,
      size: device.target_size === null || device.target_size === undefined
        ? null
        : Number(device.target_size),
      notes: null,
    };
  }

  const entry = getOtaEntry(device.ota_channel || 'stable', req);
  if (!entry) return null;
  if (entry.version && device.firmware_version && entry.version === device.firmware_version) {
    return null;
  }
  return entry;
}

/** 把某个通道指向新的固件条目并写回 manifest。 */
export function updateManifestEntry(channel, entry) {
  const manifest = readManifest();
  manifest[channel] = entry;
  fs.writeFileSync(MANIFEST_FILE, JSON.stringify(manifest, null, 2) + '\n');
  return entry;
}

export { MANIFEST_FILE };
