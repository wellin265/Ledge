# ESP-IDF 项目代码风格指南

# ESP-IDF 项目代码风格指南

> **给谁看**:需要在 ESP-IDF 工程(C / C++)中阅读、修改、新增代码的 Agent。
> **怎么用**:动手写代码前先读"四、给 Agent 的硬规则";不确定时,以当前工程已有代码为准。
> **适用范围**:本文总结自典型 ESP-IDF 项目(如 `esp32_linux_demo` 下的 demo 工程)的实际代码习惯,适用于 ESP32 / ESP32-S / ESP32-P4 等各系列芯片的工程,可直接套用。

---

## 一、项目分层总览

```
<project>/
├── main/                          ← 业务层:入口 + 业务功能模块
│   ├── main.cpp                   ← app_main:只做极简初始化 + 调业务入口
│   └── APP/<模块名>/              ← 业务模块(每模块一个目录, hpp + cpp)
├── components/
│   ├── BSP/                       ← 驱动层:每外设一个子目录
│   │   ├── MYIIC/  MYSPI/         ← 总线驱动(I2C / SPI / UART / 1-Wire…)
│   │   ├── LCD/  TOUCH/  ADC/     ← 设备驱动(ST7789 / CST816S / TCA9554…)
│   └── Middlewares/               ← 第三方库(不要动)
└── CMakeLists.txt
```

**分层职责**:驱动层只封装"怎么操作硬件";业务层只写"业务逻辑"。业务层不得绕过驱动直接操作寄存器、句柄或底层 API。

---

## 二、驱动代码风格(components/BSP/)

### 1. 目录组织

- 每个外设一个子目录,目录名常全大写:`MYIIC`、`MYSPI`、`LCD`、`TOUCH`、`ADC`、`KEY`…
- 每个驱动固定三件套:小写蛇形命名 `xxx.hpp` + `xxx.cpp` + 可选 `README.md`。
- `README.md` 必须写:硬件连接、用法示例(短代码块)、配置字段表、方法表。
- 新增驱动必须注册进组件级 `CMakeLists.txt` 的 `SRC_DIRS` / `INCLUDE_DIRS` / `REQUIRES` 三处,否则编译不进去。

### 2. 命名规则(重点)

| 对象 | 规则 | 示例 |
| --- | --- | --- |
| 类名 | 驼峰大写开头;自封装的"我的"总线加 `My` 前缀 | `MyIic`、`MySpi`、`Tca9554`、`Lcd` |
| 配置结构体 | 类名 + `Config`,字段用 C++ 默认成员初始化 | `I2cBusConfig`、`LcdPanelConfig` |
| 成员变量 | `m_` 前缀 | `m_cfg`、`m_i2c`、`m_dev_cfg` |
| 静态成员 | `s_` 前缀 | `s_initialized`、`s_bus_handle` |
| 文件作用域全局 | `g_` 前缀 | `g_i2c`、`g_tca9554` |
| 头文件保护 | `#pragma once`(统一用这个,不写 `#ifndef`) | — |
| 日志 TAG | 类内 `static constexpr const char *TAG = "LCD";` 或 cpp 顶部 `#define TAG "Adc"` | — |

**配置结构体示例**(配置项全部内联默认值,调用方传 `{}` 就是全套默认):

```cpp
struct LcdPanelConfig {
    gpio_num_t dc_io = GPIO_NUM_NC;  /* 板级引脚, 由业务层创建对象时传入 */
    gpio_num_t cs_io = GPIO_NUM_NC;
    uint32_t pclk_hz = 80 * 1000 * 1000;
    uint16_t panel_width = 240;
    uint16_t panel_height = 280;
    uint8_t default_rotation = 1;  // landscape
};
```

> 硬件参数能进 Config 结构体的都进,避免散落一堆 `#define` 魔数;旧宏如需保留,注释说明即可。
> **引脚与板级配置不写死在驱动里**:Config 中引脚等板级相关字段的默认值一律 `GPIO_NUM_NC`(或标注"业务层必填"),实际接线由业务层**创建对象时**显式传入;驱动代码不出现具体板子的引脚号,`init()` 前校验必填项(未配置返回 `ESP_ERR_INVALID_ARG`)。

### 3. 类的标准形态

```cpp
class Lcd {
public:
    Lcd(MySpi &spi, const LcdPanelConfig &dev_cfg = {});  // ① 构造注入总线引用
    void init(lcd_cfg_t lcd_config);                       // ② init 负责全部硬件初始化
    void clear(uint16_t color);                            // ③ 业务方法:小而专一
    esp_lcd_panel_handle_t getPanelHandle();               // ④ 需要时暴露底层句柄
private:
    MySpi &m_spi;                                          // ⑤ 持总线引用,不自己 new
    LcdPanelConfig m_dev_cfg;
    esp_lcd_panel_handle_t panelHandle = nullptr;
};
```

要点:

1. **外设对象注入**:设备类需要用到 SPI / I2C / UART 等外设时,构造函数接收**外设对象引用**(`MyIic &i2c` / `MySpi &spi`)+ 配置结构体默认参数;**驱动内部禁止创建外设句柄**——不调用 `spi_bus_initialize` / `spi_bus_add_device` / `i2c_new_master_bus` / `i2c_new_master_bus_device` 等底层初始化 API,外设对象与句柄统一由业务层先创建再注入。多设备可共享同一条总线(如 IO 扩展和触摸共用 I2C)。正反对照:

```cpp
/* ❌ 错误: 驱动内部自建总线、创建外设句柄 (无法共享总线, 句柄管理分散) */
class Tca9554 {
    spi_device_handle_t m_handle;          // 驱动自己持有底层句柄
    esp_err_t init() {
        spi_bus_initialize(...);           // 驱动不该碰总线初始化
        spi_bus_add_device(..., &m_handle);
        ...
    }
};

/* ✅ 正确: 注入外设对象, 驱动只持引用, 通过对象接口访问 */
class Tca9554 {
    MyIic &m_i2c;                          // 外设对象注入 (业务层创建)
    esp_err_t init() {
        m_i2c.writeRegister(0x40, reg, val);   // 经外设对象访问, 不持有底层句柄
        ...
    }
};
```

1. **init() 幂等**:重复调用直接返回,不重复初始化。`if (s_initialized) return ESP_OK;` 或 `if (tp_handle != nullptr) return ESP_OK;`
2. **错误处理**:`init()` 返回 `esp_err_t`;关键步骤用 `ESP_ERROR_CHECK(...)` 包住(失败即断言);非关键失败(如校准不可用)用 `ESP_LOGW` 降级继续。
3. **内部细节封装**:复杂内部状态(如采样统计)用类内嵌套 `struct`,不暴露给用户。
4. **注释用中文**:文件头块注释写清硬件连接和关键坑;初始化函数内用 `/* 步骤 1:… */` 分步注释。
5. **析构清理**:析构函数释放句柄和 `heap_caps` 内存,成员置 `nullptr`。

### 4. ESP-IDF 惯用法(照抄即可)

- IDF 配置结构体一律 `= {}` 清零后逐字段赋值:`esp_lcd_panel_io_spi_config_t io_config = {};`
- 日志用 `ESP_LOGI / ESP_LOGW / ESP_LOGE`,带 TAG 和参数,不用 `printf`。
- 大块缓冲用 `heap_caps_malloc(...)` + `MALLOC_CAP_DMA` / `MALLOC_CAP_INTERNAL` / `MALLOC_CAP_SPIRAM`,用完 `heap_caps_free`。
- 外设对象(总线)由业务层做成 `static` 单例,配合 `s_initialized` 防重复初始化;底层句柄(如 `spi_device_handle_t` / `i2c_master_bus_handle_t`)只在总线对象内部创建与管理,不进入设备驱动。
- 用 `pdMS_TO_TICKS(ms)` 换算延时;任务内禁止死循环裸等。

### 5. 风格差异说明

同一工程的新旧代码可能有差异(旧代码用 `#ifndef __XXX_H` 头文件保护,新代码统一用 `#pragma once`;个别模块用 `namespace` 包裹)。**扩展已有模块时跟随该模块自身风格**;新增独立模块统一用 `#pragma once`。

---

## 三、业务代码风格(main/)

### 1. 目录与入口

- `main/main.cpp` 的 `app_main()` 极简:只做 NVS 初始化(带 `ESP_ERR_NVS_NO_FREE_PAGES` 擦除重试)+ 调用业务入口函数,其他什么都不干。
- 业务按功能模块分目录:`main/APP/<模块名>/`,内含 `xxx.hpp` + `xxx.cpp`,入口函数命名模块化,如 `freertos_demo()`。
- 业务头文件按 C 风格写:小写函数声明 + `extern "C"` 包裹 + `#pragma once` 头文件保护。
- 业务模块无需自己写 CMakeLists——由 `main/CMakeLists.txt` 统一点名 `SRC_DIRS`;新增模块要加进去。

### 2. 设备对象与初始化顺序

```cpp
/* 文件作用域:设备对象(多任务共享,入口函数返回后仍存活) */
static MyIic     g_i2c(GPIO_NUM_17, GPIO_NUM_18);
static MySpi     g_spi(GPIO_NUM_0, GPIO_NUM_1);
static Tca9554  *g_tca9554 = nullptr;   /* 延迟构造(需要 g_i2c 先 init) */
static Lcd      *g_lcd = nullptr;
static Cst816s  *g_touch = nullptr;
```

- **总线对象用 static 值对象直接构造**(构造函数只有配置,无副作用)。
- **设备对象用 static 指针延迟构造**:设备依赖总线先 `init()`,所以在入口函数里用 `static Tca9554 tca(g_i2c);` 局部静态构造一次,再赋给文件作用域指针。
- 入口函数内用**编号中文注释**串起初始化顺序:`/* 1. 初始化 I2C / SPI 总线 */` → `/* 2. 构造设备对象 */` → `/* 3. 初始化 IO 扩展 */` → …
- 初始化顺序必须遵循硬件依赖(供电使能 → 设备复位 → 设备 init → 建任务),不要随意调换。

### 3. FreeRTOS 任务写法

```cpp
/* 任务配置 */
#define MESSAGE_PRIO       1
#define MESSAGE_STK_SIZE   3 * 1024

static TaskHandle_t MessageTask_Handler = nullptr;

/* 系统信息任务 */
static void messageTask(void *pvParameters) {
    const char *TAG = "message_task";
    ...
    while (1) {
        ...
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
```

规则:

- 任务配置(优先级/栈大小)用 `#define` 放文件顶部;栈大小写成 `3 * 1024` 便于阅读。
- 任务函数 `static void xxxTask(void *pvParameters)`,TAG 用局部 `const char *`。
- 任务体是 `while (1)` + `vTaskDelay(pdMS_TO_TICKS(...))`,必须显式延时让出 CPU。
- 创建用 `xTaskCreatePinnedToCore(task, "name", STK, nullptr, PRIO, &Handler, core)`,函数指针包 `reinterpret_cast<TaskFunction_t>(...)`;CPU 核按需指定(0/1)。
- 跨任务共享的对象放文件作用域 static,任务通过指针访问(如 `g_tca9554->pinSetLevel(...)`)。
- 日志以 `ESP_LOGI` 为主;打印表格/统计数据时可混用 `printf`。

### 4. CMakeLists 写法速览

- **根**:`project(<名字>)` + `EXTRA_COMPONENT_DIRS` 加第三方目录 + `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`。
- **BSP 组件**:先 `set(src_dirs ...)` / `set(include_dirs ...)` / `set(requires ...)`,再统一 `idf_component_register(SRC_DIRS ${src_dirs} INCLUDE_DIRS ${include_dirs} REQUIRES ${requires})`,末尾可按需加 `component_compile_options(-ffast-math -O3)`。
- **main 组件**:`SRC_DIRS` / `INCLUDE_DIRS` 用 `"."` 加目录逐层点名,把 APP 子目录全部包含。

---

## 四、给 Agent 的硬规则(写代码前逐条过)

1. **放对位置**:新驱动 → `components/BSP/<大写目录>/` 并注册进组件 CMakeLists;新业务 → `main/APP/<模块目录>/` 并注册进 main 的 CMakeLists;第三方库 → `components/Middlewares/`。
2. **驱动三件套**:`xxx.hpp` + `xxx.cpp` + `README.md`(用法示例、配置表、方法表)。
3. **命名**:类驼峰大写开头(总线加 `My` 前缀)、Config 结构体内联默认值、成员 `m_`、静态 `s_`、全局 `g_`;头文件一律 `#pragma once`。
4. **外设对象注入**:设备类接收外设对象引用(`MyIic &i2c` / `MySpi &spi`),绝不自己 `new` 总线、绝不创建外设句柄(禁止在驱动内调用 `spi_bus_initialize` / `spi_bus_add_device` / `i2c_new_master_bus` 等底层初始化 API,外设对象与句柄由业务层创建后注入);重复 init 必须幂等。
5. **错误处理**:关键步骤 `ESP_ERROR_CHECK`,可降级的 `ESP_LOGE/W` 后继续,函数返回 `esp_err_t`。
6. **IDF 配置**:结构体 `= {}` 清零再赋值;大缓冲 `heap_caps_malloc` 并释放;不用 `printf` 做驱动日志。
7. **注释**:中文;文件头写硬件连接与坑;初始化分步骤 `/* 步骤 N */`。
8. **任务**:配置 `#define` 放文件顶、任务函数 static、`while(1) + vTaskDelay`、`xTaskCreatePinnedToCore`。
9. **初始化顺序**:遵循硬件依赖链(总线 → 设备 → 业务),用编号注释标明。
10. **风格兼容**:扩展已有模块时,先读该模块,跟随它的风格,不要混合两种风格。
11. **引脚与板级配置**:驱动 Config 的引脚字段默认 `GPIO_NUM_NC`,不写死板级引脚;业务层创建对象时显式传入实际接线,`init()` 前校验必填项。
