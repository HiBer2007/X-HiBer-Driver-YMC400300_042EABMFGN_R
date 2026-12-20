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
 *   tty.out() << "\x1b[2J\x1b[H\x1b[31mHello\x1b[0m\r\n";
 *   tty.Present(true);                          // 流式渲染两平面并刷新
 * @endcode
 */
#ifndef XH_DRIVER_YMC400300_042EABMFGN_R_HPP
#define XH_DRIVER_YMC400300_042EABMFGN_R_HPP

#include "xh_ssd1683.hpp"
#include "xh_textlib.hpp"

#ifndef XH_YMC400300_VERSION_STRING
#define XH_YMC400300_VERSION_STRING "0.1.0"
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
  int8_t active_layer_ = -1;
  uint16_t rows_written_ = 0;
};

}  // namespace v1
}  // namespace EPD
}  // namespace XH

#endif /* XH_DRIVER_YMC400300_042EABMFGN_R_HPP */
