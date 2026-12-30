# MYIIC — I2C 主总线驱动

## 硬件连接
- SCL / SDA 由业务层在 `I2cBusConfig` 中传入，默认 `GPIO_NUM_NC`。
- 本工程接线：SCL = GPIO28，SDA = GPIO29，速率 400kHz，内部上拉开启。

## 用法示例
```cpp
I2cBusConfig cfg;
cfg.scl_io = GPIO_NUM_28;
cfg.sda_io = GPIO_NUM_29;
static MyIic i2c(cfg);
ESP_ERROR_CHECK(i2c.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `scl_io` | `GPIO_NUM_NC` | SCL 引脚，业务层必填 |
| `sda_io` | `GPIO_NUM_NC` | SDA 引脚，业务层必填 |
| `clk_hz` | 400000 | 总线速率 |
| `port` | `I2C_NUM_0` | I2C 端口号 |
| `glitch_ignore_cnt` | 7 | 毛刺过滤计数 |
| `internal_pullup` | true | 使能内部上拉 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 初始化总线，幂等 |
| `esp_err_t addDevice(addr, out_dev, scl_hz = 0)` | 挂载 7 位地址设备；`scl_hz=0` 用总线默认速率，也可单独指定（如触摸 400kHz 总线上挂 100kHz AXP2101） |
| `bool inited()` | 总线是否已初始化 |
| `i2c_master_bus_handle_t handle()` | 获取底层总线句柄（只读） |

> 同一 `MyIic` 总线可被多个驱动共享（如触摸与 AXP2101 共用 GPIO28/29），IDF6 `i2c_master` 内部按事务加锁；请通过业务层共享同一个 `MyIic` 实例，不要对相同引脚重复 `init()` 新总线。
