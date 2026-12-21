/**
 * @file    xh_driver_ymc400300_042eabmfgn_r.hpp
 * @brief   YMC400300_042EABMFGN_R 4.2 寸 400x300 黑白红三色电子纸面板驱动。
 *
 * 分层：本类只放面板专属部分（初始化序列、400x300、SSD1683 RAM 极性映射、
 * 刷新/休眠选项、流式位平面适配）；SSD1683 通用控制由 Driver_SSD1683 完成。
 *
 * 硬件资料依据：
 *   - 公开项目 cwj0417/roomled 记录同型号 YMC400300-042EABMFGN 为单颗 SSD1683，
 *     采用 GDEY042Z98 兼容初始化（400x300 BWR）；
 *   - 初始化/刷新参考 Waveshare 4.2inch e-Paper (B) V2 与 GxEPD2 GDEY042Z98：
 *     使用控制器 OTP 波形（不加载自定义 LUT），更新序列 0xF7；
 *   - 若实物为不同玻璃/批次且需要厂商专用 LUT/VCOM，请以厂商初始化代码替换
 *     Config 中的面板参数或扩展本文件。
 *
 * 作为 TextLib 输出目标：
 * @code
 *   Driver_YMC400300_042EABMFGN_R::Config cfg; // 含引脚、模式、SPI/GPIO 后端
 *   static Driver_YMC400300_042EABMFGN_R display(cfg);
 *   static XH::TEXT::v1::Terminal tty;          // 建议 static/全局（约 7.5KB）
 *   display.Init();
 *   tty.Begin(&display);                        // display 是 BitmapSink
 *   tty << "\x1b[2J\x1b[H\x1b[31mHello\x1b[0m\r\n";
 *   tty.Present(true);                          // 流式渲染两平面并刷新
 * @endcode
 */
#ifndef XH_DRIVER_YMC400300_042EABMFGN_R_HPP
#define XH_DRIVER_YMC400300_042EABMFGN_R_HPP

#include "xh_ssd1683.hpp"
#include "xh_textlib.hpp"

#ifndef XH_YMC400300_VERSION_STRING
#define XH_YMC400300_VERSION_STRING "0.2.0"
#endif
#ifndef XH_YMC400300_ENABLE_PARTIAL
#define XH_YMC400300_ENABLE_PARTIAL 0
#endif

namespace XH {
namespace EPD {
inline namespace v1 {

class Driver_YMC400300_042EABMFGN_R : public XH::TEXT::v1::BitmapSink {
 public:
  static constexpr uint16_t kWidth = 400u;
  static constexpr uint16_t kHeight = 300u;
  static constexpr uint16_t kRamWidthBytes = kWidth / 8u;       /* 50 */
  static constexpr uint16_t kRamRows = kHeight;                 /* 300 */
  static constexpr uint32_t kPlaneBytes = kRamWidthBytes * kHeight; /* 15000 */
  static constexpr const char *kModel = "YMC400300_042EABMFGN_R";

  /**
   * @brief 面板配置：直接继承控制器配置（spi/gpio/引脚及模式/写模式/DMA 阈值/超时…），
   *        再加面板级选项。示例：
   * @code
   *   Config cfg;
   *   cfg.spi = XH_SSD1683_HAL_v1_MakeSpi(&hspi1);
   *   cfg.gpio = XH_SSD1683_HAL_v1_MakeGpio();
   *   cfg.cs = ...; cfg.cs2 = ...; cfg.has_cs2 = true; // 单 IC 时 CS2 仅保持高
   *   cfg.dc = ...; cfg.rst = ...; cfg.busy = ...;
   * @endcode
   */
  struct Config : public Driver_SSD1683::Config {
    Config()
    {
      /* 面板参考复位时序：高 200ms → 低 2ms → 高 200ms（其余字段继承控制器默认）。 */
      reset_pre_ms = 200u;
      reset_low_ms = 2u;
      reset_post_ms = 200u;
    }
    uint32_t refresh_timeout_ms = 30000u; /**< 全刷最长等待（三色屏可达 10~25s） */
    uint8_t refresh_sequence = 0xF7u;     /**< SSD1683 0x22 更新序列：全刷 OTP LUT */
    uint8_t sleep_mode = 0x03u;           /**< 0x10 深睡模式（Waveshare V2 用 0x03） */
    uint8_t border_waveform = 0x05u;      /**< 0x3C 边框波形（参考 V2） */
    bool send_driver_output_control = true; /**< 初始化是否显式写 0x01=299 gate */
  };

#if XH_YMC400300_ENABLE_PARTIAL
  /**
   * @brief 单次局部刷新参数（SSD1683 Mode2 / 0x22=0xFF，仅黑白波形）。
   *
   * 依据 SSD1683 Rev1.0 0x21/0x22 寄存器、GDEY042T81 公开 Linux 驱动的
   * 2026-12-21 实测：默认采用 GxEPD2 GDEY042Z98::refresh_bw 的0x22=DC，
   * 保持初始化边框05、0x21=00。本 YMC 三色玻璃窗口 B/W 结果正确，但耗
   * 时15.25s≈全刷，不支持快速局部刷新；因此 API 默认编译关闭。
   */
  struct PartialOptions {
    uint8_t border_waveform = 0x80u;
    bool set_border_waveform = false; /**< 保持 Init 的05，与0xDC参考序列一致 */
    uint8_t update_ctrl1_a = 0x00u; /**< 0x21 byte1：0x00 两个 RAM 均参与（RED=旧帧基准） */
    uint8_t update_ctrl1_b = 0x00u;
    uint8_t update_sequence = 0xDCu; /**< GDEY042Z98 refresh_bw 序列；本屏慢波形 */
    uint32_t timeout_ms = 30000u;    /**< 本屏实测约15.25s，超时同全刷量级 */
    bool update_red_baseline = true; /**< 刷新后把新图写入 RED，作为下一次局部刷新基准 */
  };
#endif /* XH_YMC400300_ENABLE_PARTIAL */

  explicit Driver_YMC400300_042EABMFGN_R(const Config &cfg);
  ~Driver_YMC400300_042EABMFGN_R() override;
  Driver_YMC400300_042EABMFGN_R(const Driver_YMC400300_042EABMFGN_R &) = delete;
  Driver_YMC400300_042EABMFGN_R &operator=(const Driver_YMC400300_042EABMFGN_R &) = delete;

  /** @brief 配置引脚/复位/SSD1683 初始化（OTP 波形，不自动清屏、不刷新）。 */
  XH_Status Init();
  bool Inited() const { return inited_; }
  bool Asleep() const { return asleep_; }
  const Config &GetConfig() const { return cfg_; }
  Driver_SSD1683 &Controller() { return controller_; }
  const Driver_SSD1683 &Controller() const { return controller_; }

  /** @brief 用纯色填满两个 RAM 平面；refresh=true 时立即全屏刷新。 */
  XH_Status Clear(XH::TEXT::v1::TextColor color = XH::TEXT::v1::TextColor::White,
                  bool refresh = true);
  /** @brief 触发全屏刷新并等待 BUSY 释放（正常三色 OTP LUT，0xF7）。 */
  XH_Status Refresh();
  /** @brief 位图像素编码。所有位图均按行、每字节高位在前（MSB-left）。 */
  enum class BitmapFormat : uint8_t {
    Mono1 = 0,   /**< 1bpp：bit1=foreground，bit0=background；行跨距 ceil(w/8) */
    Palette2 = 1 /**< 2bpp 三色索引：00=白、01=黑、10=红、11=黑；行跨距 ceil(w/4) */
  };
  /**
   * @brief 非拥有位图视图（通常放在 Flash const 中，零拷贝）。
   *
   * @code
   * static constexpr uint8_t kQr[] = {...};
   * BitmapView v{kQr, 287u, 287u, 36u, BitmapFormat::Mono1};
   * display.DrawBitmap(56u, 6u, v); // 黑码白底，默认立即全刷
   * @endcode
   *
   * stride 可大于最小行字节数；每个像素在行内的索引始终从0开始（即使 stride
   * 有尾部填充）。Palette2 的第三个代码为保留值，按黑色处理。
   */
  struct BitmapView {
    const uint8_t *pixels = nullptr;
    uint16_t width = 0u;
    uint16_t height = 0u;
    uint32_t stride = 0u; /**< 行间距（字节），必须≥该格式一行的最小字节数 */
    BitmapFormat format = BitmapFormat::Mono1;
  };
  /**
   * @brief 将位图绘制到屏幕并铺满其余区域（无帧缓冲、逐行直接流式写两平面）。
   *
   * Mono1 可把 bit1/bit0 分别映射到任意两色 foreground/background（白/黑/红），
   * Palette2 自带三色像素（忽略 foreground/background，图像外始终白色）。
   * 位图左上角在 (x,y)，可任意像素偏移（不要求 8 对齐），必须完整位于 400×300
   * 屏内。调用会覆盖整个显示 RAM；refresh=true 时以正常三色 OTP 全刷(0xF7)。
   * 适合启动图、二维码、自定义点阵图标；不适合在现有文字上透明叠加（无读回）。
   * 未初始化/休眠返回 STATE_ERR，忙碌返回 BUSY，参数/尺寸返回 ARG_ERR/SIZE_ERR。
   */
  XH_Status DrawBitmap(uint16_t x, uint16_t y, const BitmapView &bitmap,
                       XH::TEXT::v1::TextColor foreground = XH::TEXT::v1::TextColor::Black,
                       XH::TEXT::v1::TextColor background = XH::TEXT::v1::TextColor::White,
                       bool refresh = true);
#if XH_YMC400300_ENABLE_PARTIAL
  /**
   * @brief 为 Mode2 局部刷新建立整屏 RED RAM 基准（上一帧黑白图）。
   *
   * 输入为 300 行×50 B 的 BW 平面（与 0x24 相同极性：1=白、0=黑），
   * 只写 0x26 RED RAM，不改变当前屏幕内容。必须在正常全刷并保持上电后调用；
   * 普通三色全刷会重新写两平面并使基准失效。
   */
  XH_Status PreparePartialBaseline(const uint8_t *bw_rows, uint32_t len);
  /** @brief 逐行回调版基准写入；F103 无15KB空闲帧缓冲时直接按行生成旧帧。 */
  using PartialRowProvider = bool (*)(void *ctx, uint16_t y, uint8_t *row, uint32_t row_bytes);
  XH_Status PreparePartialBaseline(PartialRowProvider provider, void *ctx);
  /**
   * @brief 局部窗口刷新（Mode2 黑白，暂不承诺保留/更新红色像素）。
   *
   * @param x,y,w,h 区域；x 与 w 必须是 8 的倍数（SSD1683 X 按字节寻址），区域在屏内。
   * @param bw_rows 新图按行连续存放，每行 w/8 字节，极性同 BW RAM（1=白、0=黑）；
   *                row_stride=0 表示紧密排列，否则为每行起始字节间距。
   * @param len bw_rows 缓冲区字节数，必须覆盖最后一行。
   * @param options 更新控制参数；默认保持0x3C=05、0x21=00 00、0x22=DC、0x20。
   *
   * 调用前须 PreparePartialBaseline 成功。流程：写窗口内新 BW 数据 → 写 0x21 →
   * 0x22 DC + 0x20 并等待 BUSY → 用同一新数据更新窗口内 RED 基准 → 恢复全屏地址窗。
   * 实测本屏有效但15.25s，与全刷无性能差异；实验性功能默认不编译。
   * 成功后仅保证黑白 Mode2 路径，红色内容需完整三色刷新恢复。
   */
  XH_Status RefreshPartial(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *bw_rows, uint32_t len, uint32_t row_stride = 0u);
  XH_Status RefreshPartial(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *bw_rows, uint32_t len, uint32_t row_stride,
                           const PartialOptions &options);
  /** @brief 当前是否已建立局部刷新 RED 基准。 */
  bool PartialBaselineReady() const { return partial_baseline_ready_; }
#endif /* XH_YMC400300_ENABLE_PARTIAL */
  /** @brief 进入 SSD1683 深睡；下次 Init() 会硬件复位并重新初始化。 */
  XH_Status Sleep();

  /* ---- BitmapSink：供 XH::TEXT::v1::Terminal::Present() 流式渲染 ---- */
  uint16_t Width() const override { return kWidth; }
  uint16_t Height() const override { return kHeight; }
  XH_Status BeginLayer(XH::TEXT::v1::BitmapLayer layer) override;
  XH_Status WriteRow(uint16_t y, const uint8_t *bits, uint32_t byte_count) override;
  XH_Status EndLayer(XH::TEXT::v1::BitmapLayer layer) override;
  XH_Status Commit(bool refresh) override;

  static const char *Model() { return kModel; }
  static const char *Version() { return XH_YMC400300_VERSION_STRING; }

 private:
  XH_Status FillRam(uint8_t command, uint8_t value);

  Config cfg_;
  Driver_SSD1683 controller_;
  bool inited_ = false;
  bool asleep_ = false;
  bool partial_baseline_ready_ = false;
  int8_t active_layer_ = -1;
  uint16_t rows_written_ = 0;
};

}  // namespace v1
}  // namespace EPD
}  // namespace XH

#endif /* XH_DRIVER_YMC400300_042EABMFGN_R_HPP */
