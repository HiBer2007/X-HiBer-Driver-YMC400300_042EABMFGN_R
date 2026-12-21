# X-HiBer-Driver-YMC400300_042EABMFGN_R

4.2 英寸 **400×300 黑白红（Accent 红/黄）三色**电子纸面板
`YMC400300-042EABMFGN_R` 的 C++17 驱动。位于
[`X-HiBer-Driver-SSD1683`](../X-HiBer-Driver-SSD1683) 之上，只做面板专属部分：

- 面板初始化序列（复位、OTP 波形、窗口、数据入口、边框、内置温度传感器）；
- 双 RAM 位平面颜色极性映射（黑/白/红或黄）；
- 全屏清屏、刷新、深睡；
- 0.2.0：1bpp 自定义点阵/图标/二维码与 2bpp 三色索引位图，逐行流式写两 RAM 平面，无帧缓冲；
- 作为 `XH::TEXT::v1::BitmapSink`，被
  [`X-HiBer-Module-TextLib`](../X-HiBer-Module-TextLib) 的 `Terminal` 直接流式渲染。

## 硬件依据与重要声明

公开资料未找到该精确料号的厂商完整规格书。实现依据：

1. 公开项目 `cwj0417/roomled` 记录同型号 `YMC400300-042EABMFGN` 为 **单颗 SSD1683**、
   400×300 黑白红三色，并使用 GxEPD2 的 `GDEY042Z98` 驱动类；
2. 初始化/刷新时序参考 Waveshare 4.2inch e-Paper (B) V2（`EPD_4in2b_V2`）与
   GxEPD2 `GDEY042Z98`：使用控制器 **OTP 波形**，初始化不下载自定义 LUT；
3. 三色刷新序列 `0xF7`，休眠 `0x10/0x03`；参考项目实测该屏全刷约 9.4 s，
   通用三色 4.2 寸通常在 10~25 s，本驱动默认 BUSY 超时 30 s。

> **实物验证已通过**：初测失败是屏幕排线插反；更正后由 STM32F103C8 + DAP + CH340
> 实物烧录运行，Mode0/8-bit、SPI1 DMA 下完整忙周期成功等待约 **16.6s**（已从初测1.125MHz提升至18MHz写时钟），
> 随后深睡成功，画面标题/三色说明/红字正常。三色全刷较慢，**禁止高频连续刷新**：
> 仅在内容变化且上一次 BUSY 已释放后刷新，建议两次全刷间隔约 30s（以厂商规格为准）。
> 若实际面板批次需要专用 LUT/VCOM/时序，请以厂商初始化代码替换/扩展现有初始化表。
> 不要假设所有 400×300 三色玻璃共用同一套 LUT。

### CS2 与单/双 IC

本型号按单颗 SSD1683 处理。板上的 `CS2` 脚是 9 针驱动板的第二片选预留，
`has_cs2=true` 时核心会把它配置为推挽输出并保持高电平，不参与寻址。
若你实际拿到的屏是双 SSD1683 合封/双 IC 版本，则当前面板驱动不适用，需要另写双 IC 面板驱动
（两颗 IC 分别初始化、各管半屏、共享或分别等待 BUSY）。

## 面板参数

| 项目 | 值 |
| --- | --- |
| 分辨率 | 400×300 |
| 颜色 | 白、黑、红（若玻璃为黑/白/黄，则 Accent 显示黄色） |
| 控制器 | SSD1683，OTP LUT |
| 每行 RAM 字节 | 400 / 8 = **50 B** |
| 每平面 RAM | 50 × 300 = **15000 B** |
| 双平面 RAM | 30000 B（驱动不要求在 MCU 里整帧缓存） |
| RAM 0x24 (BW) | `1`=白、`0`=黑；驱动对 Primary 墨位取反后写入 |
| RAM 0x26 (Accent) | `1`=红/黄、`0`=不显示彩色；与 Accent 墨位同相 |
| 像素颜色编码 | 白 = Primary 0 / Accent 0；黑 = Primary 1 / Accent 0；红/黄 = Primary 0 / Accent 1 |

TextLib 的 `BitmapLayer::Primary` 位为 1 表示黑墨；`BitmapLayer::Accent` 位为 1 表示红/黄墨。
面板驱动完成 RAM 极性转换。

## 集成

```cmake
set(XH_OS_BACKEND "none" CACHE STRING "" FORCE)
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-Module-TextLib)
add_subdirectory(submodules/X-HiBer-Driver-SSD1683)
add_subdirectory(submodules/X-HiBer-Driver-YMC400300_042EABMFGN_R)

# OBJECT 库需将三者的对象文件都加入最终链接
target_link_libraries(app PRIVATE
    xhiber_ymc400300
    xhiber_ssd1683
    xhiber_textlib
)
```

若上游目标未提前加入，面板库的 CMake 会尝试 `../X-HiBer-Driver-SSD1683` 与
`../X-HiBer-Module-TextLib`。缓存变量：`XH_YMC400300_LIB_TYPE`（默认 `OBJECT`，可选 `STATIC`）、
`XH_YMC400300_BUILD_TESTS`（默认 `OFF`）。

## 对象初始化与常用 API

```cpp
#include "xh_ssd1683_bsp_hal.h"
#include "xh_driver_ymc400300_042eabmfgn_r.hpp"

using namespace XH::EPD::v1;
using namespace XH::TEXT::v1;

Driver_YMC400300_042EABMFGN_R::Config cfg; // 继承 Driver_SSD1683::Config
cfg.spi  = XH_SSD1683_HAL_v1_MakeSpi(&hspi1);
cfg.gpio = XH_SSD1683_HAL_v1_MakeGpio();
cfg.cs   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_10);
cfg.cs2  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_12);
cfg.has_cs2 = true;                 // CS2 仅保持高（单 IC 面板）
cfg.dc   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_1);
cfg.rst  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_0);
cfg.busy = XH_SSD1683_HAL_v1_InputPin(GPIOB, GPIO_PIN_11, GPIO_PULLDOWN);
cfg.write_mode = SpiWriteMode::Auto; // DMA 可选；行 50B、填充 128B
cfg.dma_threshold = 32;

static Driver_YMC400300_042EABMFGN_R display(cfg); // 全局/静态更省栈
if (display.Init() != XH_STATUS_OK) { /* 复位/初始化失败 */ }

display.Clear(TextColor::White, true); // 全白并全刷（也可 Clear 后自己 Refresh）
display.Sleep();
```

### `Config` 面板级默认值

继承字段见 [`X-HiBer-Driver-SSD1683`](../X-HiBer-Driver-SSD1683/README.md)。构造 `Config` 时设置：

| 字段 | 默认 | 说明 |
| --- | --- | --- |
| `reset_pre_ms/reset_low_ms/reset_post_ms` | `200/2/200` | Waveshare 参考时序：高→低→高 |
| `refresh_timeout_ms` | `30000` | 全刷 BUSY 超时 |
| `refresh_sequence` | `0xF7` | `0x22` 更新序列：OTP LUT 全刷 |
| `sleep_mode` | `0x03` | `0x10` 深睡模式 |
| `border_waveform` | `0x05` | `0x3C` 边框波形 |
| `send_driver_output_control` | `true` | 初始化写 `0x01 = {0x2B,0x01,0x00}`（300 gate） |

### 方法

| 方法 | 说明 |
| --- | --- |
| `Init()` | 配置/复位/初始化。已初始化且未休眠时幂等；休眠后再次调用会重新硬件复位+初始化 |
| `Clear(color, refresh=true)` | 以白/黑/Accent 填充两平面；`refresh=true` 立即全刷 |
| `Refresh()` | 写入并等待 `0x22=0xF7 → 0x20`；全刷期间 BUSY 约 10~25 s |
| `Sleep()` | 发 `0x10=0x03` 深睡；之后仅 `Init()` 可重新唤醒 |
| `Controller()` | 取底层 `Driver_SSD1683&`（必要时发原始命令/配置特殊波形） |
| `Width()/Height()` | `BitmapSink`：400 / 300 |
| `BeginLayer/WriteRow/EndLayer/Commit` | `BitmapSink` 流式双平面接口，通常由 `Terminal::Present()` 调用 |
| `Version()/Model()` | 版本与型号码 |

`BeginLayer(Primary)` 打开 `0x24` 数据流；`BeginLayer(Accent)` 打开 `0x26` 数据流。
`WriteRow` 必须按 `y=0..299` 顺序调用，每次恰好 50 字节；少写一行 `EndLayer` 返回
`XH_STATUS_SIZE_ERR`。`Commit(refresh)` 在所有层完整写入后调用，`refresh=true` 触发 `Refresh()`。

## 图片与自定义点阵（0.2.0）

`Driver_YMC400300_042EABMFGN_R::BitmapView` 是非拥有视图，数据通常为 Flash `const`，零拷贝：

```cpp
namespace Qr = XH::Assets::QrBilibili_BV1GJ411x7h7;
const XH::EPD::v1::Driver_YMC400300_042EABMFGN_R::BitmapView qr{
    Qr::kMono1, Qr::kSizePx, Qr::kSizePx, Qr::kStrideBytes,
    XH::EPD::v1::Driver_YMC400300_042EABMFGN_R::BitmapFormat::Mono1};

// 默认黑码白底、立即全刷；也可传 foreground/background 或 refresh=false
display.DrawBitmap(56u, 6u, qr);
```

| 格式 | 每像素 | 编码 | 最小 stride |
| --- | --- | --- | --- |
| `Mono1` | 1bpp，MSB-left | bit1=foreground、bit0=background；两色可各选白/黑/红 | `ceil(width/8)` |
| `Palette2` | 2bpp，MSB-left | `00`=白、`01`=黑、`10`=红/黄、`11`=保留（按黑）；三色自带，图像外白 | `ceil(width/4)` |

- `(x,y)` 左上角可任意像素偏移，不要求 8 对齐；位图必须完整位于 400×300 内。
- 内部只保留两行 `uint8_t[50]` 临时缓冲，逐行重建并分别流入 `0x24`/`0x26`；不需要15KB/30KB 帧缓冲。
- `DrawBitmap` 会覆盖整个显示 RAM（Mono1 图像外涂 background，Palette2 图像外白），不是透明叠加；
  若需文字+图片混排，可把整页预渲染成位图或另外生成带有图文的 Palette2 资源。
- 默认 `refresh=true` 走正常三色 `0xF7` 全刷。错误：未初始化/休眠 `STATE_ERR`、正在 `BeginLayer` 流中 `BUSY`、
  空指针/越界/未知格式/颜色 `ARG_ERR`、行跨距不足或乘法溢出 `SIZE_ERR`。
- 本工程实拍例：`App/qr_bilibili_bv1gj411x7h7.hpp` 为 URL
  `https://www.bilibili.com/video/BV1GJ411x7h7/` 的静态二维码（离线生成，固件构建不依赖 Python）：
  QR Model2、ECC Q、版本4（33×33 模块）、4 模块静区、模块7px → **287×287**，10,332B Flash，
  位于 `(56,6)`。已上板并由手机实测**清晰、可扫描出该 Bilibili URL**。

## 作为 TextLib 的流输出目标

```cpp
static Driver_YMC400300_042EABMFGN_R display(cfg); // 静态/全局
static XH::TEXT::v1::Terminal tty;                 // 约 7.5KB，别放任务栈

display.Init();
tty.Begin(&display);                               // display 是 BitmapSink
tty << "\x1b[2J\x1b[H"
    << "\x1b[4mTitle\x1b[0m\r\n"
    << "\x1b[31mRED\x1b[0m / BLACK\r\n";
tty.Present(true);                                 // 流式写两平面 + 全刷
```

`Terminal` 只保存字符栅格（默认 `line_gap=1px`，8×8 字体 → 行距 9px → 50×33 栅格），不保存 30KB 位图。`Present()` 先渲染 Primary 逐行流入
RAM 0x24，再渲染 Accent 逐行流入 RAM 0x26；栈上仅需一行 50 字节（TextLib 内部 80 字节上限）。
典型 STM32F103C8T6 全镜像（本工程 App + 库 + HAL，Debug）：
接入多尺寸驱动集并改用 TextLib 0.5.0 原生/CJK 字库、轻量后端及 0.2.0 图片 API/287×287 QR 后，本工程 Debug 为
FLASH **58,356 B / 64 KB（89.04%，拉丁24px 51字符 + 中文16px 自动裁剪40字形 + QR 三页）**，RAM **10,496 B / 20 KB（含 7.4KB 字符栅格）**；
具体数字随链接的驱动集略有变化，以主工程构建日志为准。

注意：`Present(false)` 只写 RAM 不刷新玻璃；`Present(true)` 才调用 `Refresh()`。
单独修改 `tty` 内容不会自动刷新。三色 SSD1683 面板默认不做局刷/快刷封装，避免错误 LUT 导致残影。

### 局部刷新实验（默认禁用）

2026-12-21 在实物上验证了局部地址窗 + SSD1683 Mode2；结论是**本 YMC400300 三色玻璃不支持快速局部刷新**：

- `0x3C=0x80、0x21=00 00、0x22=0xFF`：BUSY 正常释放但约15.33s，RED 被当成红色导致粉红块；
- `0x21=0x40` 旁路 RED + `0xFF`：窗口黑白正确，仍15.332s；
- `0xB9` 预载 + `0xCF`：仍15.331s；
- GxEPD2 `GDEY042Z98::refresh_bw` 原始参考 `0x22=0xDC`、保持边框0x05、`0x21=00`：窗口黑白正确、无色彩/残影，仍15.251s，仅比全刷15.330s快约79ms。

因此实验 API（`PreparePartialBaseline/RefreshPartial/PartialOptions`）由 CMake `XH_YMC400300_ENABLE_PARTIAL` 保护，**默认OFF，不编入默认ELF**；主工程 `XH_EPD_PARTIAL_TEST` 同样默认OFF，仅保留实验应用与串口实测记录，后续遇到不同批次/支持快刷的玻璃时可重新开启验证。正常固件继续只使用全刷 `0xF7`。

## 验证

主机测试 `tests/test_ymc400300.cpp` 用假 SPI/GPIO 后端 + 假 BUSY 时间：

- 校验 `Init()` 命令顺序与参数（硬件复位 → 0x12 + 10ms → 0x01 → 0x11 → 0x44/0x45/0x4E/0x4F → 0x3C → 0x18）及 200/2/200 ms 复位；
- 校验白/黑/Accent 三色清屏的两平面 15000 字节内容与 `0x22=0xF7 → 0x20` 刷新；
- 校验 Primary 逐字节取反、Accent 原相，以及 300 行顺序、长度/提前结束错误；
- 校验 Auto/Blocking DMA 选择、休眠与重新初始化；
- 用真实 `Terminal` + `Present()` 输出 `"Hello RED"`，从捕获的 SPI 流反解 0x24/0x26 RAM，
  验证 H/e 黑字只进 Primary、R 红字只进 Accent、背景白与后续行空白。
- 0.2.0 图片：逐屏验证 Mono1（非8对齐 x/非整字节宽/尾部 padding/两色映射/全屏背景）、
  Palette2（00白/01黑/10红/11黑、行跨距）、原始双 RAM 极性、默认刷新 `F7`，以及格式/尺寸/跨距/忙/休眠错误。

```bash
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror ^
  -I../X-HiBer-OS/Interface/include ^
  -I../X-HiBer-Module-TextLib/include ^
  -I../X-HiBer-Driver-SSD1683/include -Iinclude ^
  -DXH_SSD1683_VERSION_STRING=\"0.1.0\" ^
  -DXH_TEXTLIB_VERSION_STRING=\"0.5.0\" ^
  -DXH_YMC400300_VERSION_STRING=\"0.2.0\" ^
  ../X-HiBer-Driver-SSD1683/src/xh_ssd1683.cpp ^
  ../X-HiBer-Module-TextLib/src/xh_textlib.cpp ^
  src/xh_driver_ymc400300_042eabmfgn_r.cpp tests/test_ymc400300.cpp ^
  -o test_ymc400300.exe
./test_ymc400300.exe   # test_ymc400300: ALL PASS
```

## 上板检查清单

1. 3V3 供电、共地；不要向信号/3V3 接 5V；刷新瞬间保证 3.3V 不掉压。
2. BOOT0=0 正常启动；若用 STM32F103C8T6 的 Blue Pill 板，确认 PB12/CS2 未被其他外设占用。
3. 逻辑分析仪/示波器看：SCK 空闲低、Mode0、8bit、MSB；上电初始 CS/CS2/DC/RST 高；
   `0x12` 后 BUSY 应短暂高再低；`0x20` 后 BUSY 高约 10~25 s。
4. 若 BUSY 永远高：核对是否驱动板反相了 BUSY（必要时 `busy_active_high=false` 或换上下拉）。
5. 若命令有响应但图像颜色/对比不对：核对玻璃实际 OTP 波形、边框/更新序列及厂商初始化代码。

## 许可证

本项目采用 **OH IT'S HiBer'S SHIT 有限开源许可证（OIHS）版本 1.3**（OIHS 仓库：https://github.com/HiBer2007/OIHS）。
非商业使用按 OIHS 授予的有限权利进行；商业使用、再分发及其他未明确授予的权利须取得书面 OIHS-UAL。
贡献受 OIHS-CLA 管辖。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.3
