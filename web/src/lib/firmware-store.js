/**
 * 固件内存仓库。
 *
 * 部署环境是没有可写卷的容器，固件不能落盘，因此保存在进程内存里：
 * - 上传后立即生效，OTA 下载从内存直接读；
 * - 进程重启后需要重新上传（manifest.json 仍可作为只读的初始配置）。
 */
const files = new Map();    // filename -> entry（保留旧版本，已下发的 OTA 链接不失效）
const channels = new Map(); // channel -> filename（每通道指向最新上传的版本）

export function saveFirmware({ channel, version, filename, md5, size, notes, data }) {
  const entry = {
    channel,
    version,
    filename,
    url: `/firmware/${filename}`,
    md5,
    size,
    notes: notes ?? null,
    uploaded_at: new Date().toISOString(),
    data,
  };
  files.set(filename, entry);
  channels.set(channel, filename);
  return entry;
}

export function getFirmwareByChannel(channel) {
  const filename = channels.get(channel);
  return filename ? files.get(filename) ?? null : null;
}

export function getFirmwareByFilename(filename) {
  return files.get(filename) ?? null;
}

/** 列表（不含二进制数据），按通道返回最新版本。 */
export function listFirmware() {
  const result = {};
  for (const [channel, filename] of channels) {
    const { data, ...meta } = files.get(filename);
    result[channel] = meta;
  }
  return result;
}
