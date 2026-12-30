# MYIIC — I2C 主总线驱动

## 硬件连接
- SCL / SDA 由业务层在 `I2cBusConfig` 中传入，默认 `GPIO_NUM_NC`。
- 3.48 寸屏示例接线：SCL = GPIO1，SDA = GPIO0，端口 `I2C_NUM_0`，内部上拉开启；触摸 400kHz，AXP2101/OV3660 SCCB 100kHz。
- 同一条总线可同时挂触摸、AXP2101(0x34)、OV3660 SCCB(0x3C)。

## 用法示例
```cpp
I2cBusConfig cfg;
cfg.scl_io = GPIO_NUM_1;
cfg.sda_io = GPIO_NUM_0;
static MyIic i2c(cfg);
ESP_ERROR_CHECK(i2c.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `scl_io` | `GPIO_NUM_NC` | SCL 引脚，业务层必填 |
| `sda_io` | `GPIO_NUM_NC` | SDA 引脚，业务层必填 |
| `clk_hz` | 400000 | 旧 `addDevice(addr, out_dev)` 接口的默认速率；新接口按设备传入 SCL |
| `port` | `I2C_NUM_0` | I2C 端口号 |
| `glitch_ignore_cnt` | 7 | 毛刺过滤计数 |
| `internal_pullup` | true | 使能内部上拉 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 初始化总线与递归互斥锁，幂等 |
| `esp_err_t addDevice(addr, out_dev)` | 兼容旧接口：按 `clk_hz` 挂载设备并返回原始设备句柄 |
| `esp_err_t addDevice(addr7, scl_hz, MyIicDevice **out, timeout_ms)` | 新接口：返回带超时的寄存器设备对象，由调用方 delete |
| `esp_err_t probe(addr7, timeout_ms)` / `reset()` | 地址探测 / 总线异常复位 |
| `i2c_master_bus_handle_t handle()` | 获取底层总线句柄（只读） |

## MyIicDevice 方法

| 方法 | 说明 |
|---|---|
| `writeReg` / `writeRegs` | 写 1 或多个连续寄存器（数据最多 16 字节） |
| `readReg` / `readRegs` | 带寄存器地址回读 |
| `transmit` / `transmitReceive` | 原始 I2C 收发，自动持有总线锁 |

`MyIic::lock()/unlock()` 为递归互斥量；设备对象每次事务自动加锁，析构时注销 I2C 设备。
