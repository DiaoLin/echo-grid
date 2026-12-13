# OTA 固件目录

**推荐：直接在设备管理页上传**

打开 `/devices.html` →「固件仓库」→ 选择 `.bin` 文件、填写版本号、选择通道，点「上传固件」。
接口：`POST /api/firmware/upload`（multipart：`file`、`version`、`channel`，后端启用 `INGEST_TOKEN` 时需携带令牌）。

上传的固件**只保存在进程内存中**：部署环境是没有可写卷的容器，所以不落盘；
设备通过 `/firmware/<文件名>` 从内存下载。进程重启后需要重新上传。

`manifest.json` 仍可作为只读的初始配置（内存中没有该通道的固件时使用）。
手动放置方式：把 ESP-IDF 编译生成的 `build/echogrid.bin` 复制到这里，然后在 `manifest.json` 中登记版本信息（需要可写卷）。

示例：

```json
{
  "stable": {
    "version": "0.1.0",
    "url": "/firmware/echogrid-0.1.0.bin",
    "md5": "请替换为 md5sum 结果",
    "size": 1234567,
    "notes": "首个 ESP-IDF 固件"
  },
  "beta": null
}
```

- `url` 可以是 `/firmware/...` 相对路径，也可以是完整 `https://` 地址。
- 相对路径对应的文件必须真实存在于本目录，否则接口会返回没有可用 OTA。
- 设备通过 `POST /api/devices/:device_id/heartbeat` 拿到 OTA 信息，使用 `esp_https_ota` 下载并写入 OTA 分区。
- 后台页面“设备管理”可以按通道一键下发 OTA，也可以清空已下发的目标版本。

生成 MD5（Windows PowerShell）：

```powershell
Get-FileHash .\echogrid-0.1.0.bin -Algorithm MD5
```

建议保留至少一个旧固件，确认新固件可启动后再删除。
