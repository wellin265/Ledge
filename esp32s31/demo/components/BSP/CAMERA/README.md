# CAMERA — OV3660 DVP 摄像头

## 硬件连接（ESP32-S31）

| 信号 | GPIO |
|---|---|
| DVP D0..D7（Y2..Y9） | GPIO46、47、48、49、50、51、52、53 |
| PCLK | GPIO54 |
| XCLK | GPIO55（DVP 主机输出 20MHz） |
| VSYNC | GPIO56 |
| DE / HREF | GPIO57 |
| SCCB SDA / SCL | 与触摸共用 GPIO0 / GPIO1，7-bit 地址 `0x3C` |
| PWDN / RESET | 仅外部电阻，不接 MCU |

## 用法示例

```cpp
static Ov3660Camera cam(g_i2c, makeCameraConfig());
ESP_ERROR_CHECK(cam.init());
CameraFrame frame;
if (cam.acquireFrame(&frame, 200) == ESP_OK) {
    /* frame.data 为 240x240 RGB565 大端 */
    cam.releaseFrame(frame.slot);
}
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `data_io[8]` | GPIO46/47/48/49/50/51/52/53 | D0..D7 |
| `pclk_io` / `xclk_io` | GPIO54 / GPIO55 | 摄像头像素时钟 / 主时钟输出 |
| `vsync_io` / `de_io` | GPIO56 / GPIO57 | 帧同步 / 数据有效 |
| `reset_io` / `pwdn_io` | `GPIO_NUM_NC` | 本板只由外部电阻控制 |
| `width` / `height` | 240 / 240 | 匹配官方 RGB565_BE 240x240 格式 |
| `xclk_hz` | 20MHz | 该格式要求的输入时钟 |
| `sccb_hz` | 100kHz | SCCB 速率 |
| `frame_count` | 3 | PSRAM DMA 帧缓冲数量，2–3 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 探测 OV3660、配置 RGB565_BE、启动 DVP 与出流，幂等 |
| `void deinit()` | 停止采集、注销 SCCB/传感器、释放帧缓冲 |
| `esp_err_t acquireFrame(CameraFrame *, uint32_t)` | 等待并借出最新完成帧 |
| `void releaseFrame(int32_t slot)` | 归还帧，之后 ISR 才能复用该缓冲 |
| `uint32_t capturedFrames()` / `errorCount()` | 已采集帧数 / 回调错误计数（含无法匹配帧缓冲的完成事务） |

## 实现说明与已知限制

- 使用官方 `espressif/esp_cam_sensor` 的 OV3660 驱动与 RGB565_BE 240x240 配置，DVP 控制器使用 IDF `esp_driver_cam`。
- 3 块 PSRAM DMA 缓冲，ISR 用原子位图管理；未被取走的旧帧会被最新帧覆盖，任务借出的帧不会被覆盖。
- IDF DVP 完成中断 `esp_cam_ctlr_recv_frame_done_isr` 会先调用 `on_get_new_trans` 为下一帧启动 DMA，再回调上一帧的 `on_trans_finished`。因此完成回调必须按 `trans->buffer` 匹配 `m_frames[]` 找出完成槽，不能读取“当前填帧槽”：否则 ready 会指向 DMA 正在写入的缓冲，并造成 busy 位泄漏。匹配失败时 `errorCount()` 递增并丢弃该完成通知。
- **当前主流程（`lcd_lvgl()` → `UI_APP`）尚未初始化摄像头**，原 GSP 显示框架已移除，本驱动不参与当前三页显示。早期测试任务曾把 240×240 RGB565_BE 按 2×2 最近邻缩小到 120×120 用 PSRAM 缓冲提交给 GSP Canvas（非阻塞提交失败不转移所有权、由任务归还槽位）；后续若要恢复摄像头页面，需改用 LVGL canvas/image 缓冲渲染，并在启用前自行初始化 PMIC 相机电源轨。
- 当前只启用 RGB565 预览格式；抓拍由业务层把 240x240 RGB565 转 BMP，不切换到 JPEG 输出格式。
- 引脚映射按原理图：Y2..Y9(D0..D7)=GPIO46..53、PCLK=GPIO54、XCLK=55、VSYNC=56、DE/HREF=57。
- 供电来自 AXP2101 BLDO2=2.8V、DLDO2=1.5V，由 AXP2101 驱动在启动时显式使能。
