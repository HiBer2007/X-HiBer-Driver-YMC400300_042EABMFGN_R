/**
 * @file    xh_driver_ymc400300_042eabmfgn_r.cpp
 * @brief   YMC400300_042EABMFGN_R 面板驱动实现。
 */
#include "xh_driver_ymc400300_042eabmfgn_r.hpp"

#include <cstring>

namespace XH {
namespace EPD {
inline namespace v1 {

namespace {

bool IsOk(XH_Status status)
{
  return status == XH_STATUS_OK;
}

}  // namespace

Driver_YMC400300_042EABMFGN_R::Driver_YMC400300_042EABMFGN_R(const Config &cfg)
    : cfg_(cfg),
      controller_(static_cast<const Driver_SSD1683::Config &>(cfg))
{
}

Driver_YMC400300_042EABMFGN_R::~Driver_YMC400300_042EABMFGN_R() = default;

XH_Status Driver_YMC400300_042EABMFGN_R::Init()
{
  if (inited_ && !asleep_) {
    return XH_STATUS_OK;
  }
  XH_Status status = controller_.Init();
  if (!IsOk(status)) {
    return status;
  }

  /* 硬件复位 + 等待空闲（参考 Waveshare 4.2 V2 初始化时序）。 */
  status = controller_.HardwareReset();
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.WaitBusy();
  if (!IsOk(status)) {
    return status;
  }

  /* 软复位 0x12 + 固定 10ms + BUSY，严格按 SSD1683 Rev1.0 9.1 Step 2。 */
  status = controller_.SoftReset();
  if (!IsOk(status)) {
    return status;
  }

  if (cfg_.send_driver_output_control) {
    /* Driver Output Control：MUX = 300 gates（0x012B）。 */
    const uint8_t output[3] = {
        static_cast<uint8_t>((kHeight - 1u) & 0xFFu),
        static_cast<uint8_t>(((kHeight - 1u) >> 8) & 0xFFu),
        0x00u};
    status = controller_.WriteCommandData(0x01u, output, sizeof(output));
    if (!IsOk(status)) {
      return status;
    }
  }
  /* SSD1683 Rev1.0 9.1 Step 3：0x01 → 0x11 → RAM 窗口 0x44/0x45/0x4E/0x4F → 0x3C。 */
  status = controller_.SetDataEntryMode(0x03u);
  if (!IsOk(status)) {
    return status;
  }
  /* 全屏 RAM 窗口：列字节 0..49，行 0..299；游标回 (0,0)。 */
  status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                  0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.WriteCommandData(0x3Cu, &cfg_.border_waveform, 1u);
  if (!IsOk(status)) {
    return status;
  }
  /* 9.1 Step 4 的温度来源：芯片内置温度传感器（3-color OTP LUT 使用）。 */
  const uint8_t temp_sensor = 0x80u;
  status = controller_.WriteCommandData(0x18u, &temp_sensor, 1u);
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.WaitBusy();
  if (!IsOk(status)) {
    return status;
  }
  active_layer_ = -1;
  rows_written_ = 0u;
  partial_baseline_ready_ = false;
  inited_ = true;
  asleep_ = false;
  return XH_STATUS_OK;
}

XH_Status Driver_YMC400300_042EABMFGN_R::FillRam(uint8_t command, uint8_t value)
{
  XH_Status status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                            0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.BeginStream(command);
  if (!IsOk(status)) {
    return status;
  }
  uint8_t chunk[128];
  std::memset(chunk, value, sizeof(chunk));
  uint32_t remaining = kPlaneBytes;
  while (remaining > 0u) {
    const uint32_t count = (remaining > sizeof(chunk)) ? static_cast<uint32_t>(sizeof(chunk)) : remaining;
    status = controller_.StreamData(chunk, count);
    if (!IsOk(status)) {
      /* StreamData 出错时已经释放片选并清除流状态。 */
      return status;
    }
    remaining -= count;
  }
  return controller_.EndStream();
}

XH_Status Driver_YMC400300_042EABMFGN_R::Clear(XH::TEXT::v1::TextColor color, bool refresh)
{
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  /* 0x24(BW)：1=白，0=黑；0x26(Accent)：1=红/黄，0=不显示彩色。 */
  const uint8_t bw = (color == XH::TEXT::v1::TextColor::Black) ? 0x00u : 0xFFu;
  const uint8_t accent = (color == XH::TEXT::v1::TextColor::Accent) ? 0xFFu : 0x00u;
  XH_Status status = FillRam(0x24u, bw);
  if (!IsOk(status)) {
    return status;
  }
  status = FillRam(0x26u, accent);
  if (!IsOk(status)) {
    return status;
  }
  if (refresh) {
    return Refresh();
  }
  return XH_STATUS_OK;
}

XH_Status Driver_YMC400300_042EABMFGN_R::Refresh()
{
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  return controller_.Refresh(cfg_.refresh_sequence, cfg_.refresh_timeout_ms);
}

#if XH_YMC400300_ENABLE_PARTIAL
/* 实验性部分刷新：在本 YMC 三色玻璃上有效但耗时约15.25s≈全刷，默认不编译。 */
XH_Status Driver_YMC400300_042EABMFGN_R::PreparePartialBaseline(const uint8_t *bw_rows,
                                                               uint32_t len)
{
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  if (bw_rows == nullptr) {
    return XH_STATUS_ARG_ERR;
  }
  if (len < static_cast<uint32_t>(kPlaneBytes)) {
    return XH_STATUS_SIZE_ERR;
  }
  XH_Status status = controller_.SetDataEntryMode(0x03u);
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                  0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.BeginStream(0x26u);
  if (!IsOk(status)) {
    return status;
  }
  for (uint16_t y = 0u; y < kHeight; ++y) {
    status = controller_.StreamData(bw_rows + static_cast<uint32_t>(y) * kRamWidthBytes,
                                    kRamWidthBytes);
    if (!IsOk(status)) {
      (void)controller_.EndStream();
      return status;
    }
  }
  status = controller_.EndStream();
  if (IsOk(status)) {
    partial_baseline_ready_ = true;
  }
  return status;
}

XH_Status Driver_YMC400300_042EABMFGN_R::PreparePartialBaseline(PartialRowProvider provider,
                                                               void *ctx)
{
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  if (provider == nullptr) {
    return XH_STATUS_ARG_ERR;
  }
  XH_Status status = controller_.SetDataEntryMode(0x03u);
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                  0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.BeginStream(0x26u);
  if (!IsOk(status)) {
    return status;
  }
  uint8_t row[kRamWidthBytes];
  for (uint16_t y = 0u; y < kHeight; ++y) {
    std::memset(row, 0xFF, sizeof(row));
    if (!provider(ctx, y, row, sizeof(row))) {
      (void)controller_.EndStream();
      return XH_STATUS_ARG_ERR;
    }
    status = controller_.StreamData(row, sizeof(row));
    if (!IsOk(status)) {
      (void)controller_.EndStream();
      return status;
    }
  }
  status = controller_.EndStream();
  if (IsOk(status)) {
    partial_baseline_ready_ = true;
  }
  return status;
}

XH_Status Driver_YMC400300_042EABMFGN_R::RefreshPartial(
    uint16_t x, uint16_t y, uint16_t w, uint16_t h,
    const uint8_t *bw_rows, uint32_t len, uint32_t row_stride)
{
  return RefreshPartial(x, y, w, h, bw_rows, len, row_stride, PartialOptions{});
}

XH_Status Driver_YMC400300_042EABMFGN_R::RefreshPartial(
    uint16_t x, uint16_t y, uint16_t w, uint16_t h,
    const uint8_t *bw_rows, uint32_t len, uint32_t row_stride,
    const PartialOptions &options)
{
  const bool had_baseline = partial_baseline_ready_;
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  if ((bw_rows == nullptr) || (w == 0u) || (h == 0u) ||
      ((x & 7u) != 0u) || ((w & 7u) != 0u) ||
      (static_cast<uint32_t>(x) + w > kWidth) ||
      (static_cast<uint32_t>(y) + h > kHeight)) {
    return XH_STATUS_ARG_ERR;
  }
  /* 0x21 byte1：0x00=两个 RAM 参与（RED 作旧帧参照）；0x40=旁路 RED（只画 BW）。 */
  if (((options.update_ctrl1_a != 0x00u) && (options.update_ctrl1_a != 0x40u)) ||
      (options.update_ctrl1_b != 0x00u)) {
    return XH_STATUS_ARG_ERR;
  }
  if (!had_baseline) {
    return XH_STATUS_STATE_ERR;
  }
  const uint32_t row_bytes = static_cast<uint32_t>(w / 8u);
  const uint32_t stride = (row_stride == 0u) ? row_bytes : row_stride;
  if (stride < row_bytes) {
    return XH_STATUS_ARG_ERR;
  }
  const uint64_t required = static_cast<uint64_t>(h - 1u) * stride + row_bytes;
  if (static_cast<uint64_t>(len) < required) {
    return XH_STATUS_SIZE_ERR;
  }
  const uint8_t x_start = static_cast<uint8_t>(x / 8u);
  const uint8_t x_end = static_cast<uint8_t>(x_start + row_bytes - 1u);
  const uint16_t y_end = static_cast<uint16_t>(y + h - 1u);

  auto send_region = [&](uint8_t command) -> XH_Status {
    XH_Status st = controller_.SetDataEntryMode(0x03u);
    if (!IsOk(st)) {
      return st;
    }
    st = controller_.SetRamArea(x_start, x_end, y, y_end);
    if (!IsOk(st)) {
      return st;
    }
    st = controller_.BeginStream(command);
    if (!IsOk(st)) {
      return st;
    }
    for (uint16_t row = 0u; row < h; ++row) {
      st = controller_.StreamData(bw_rows + static_cast<uint32_t>(row) * stride, row_bytes);
      if (!IsOk(st)) {
        (void)controller_.EndStream();
        return st;
      }
    }
    return controller_.EndStream();
  };

  /* 1) 新图写入 BW RAM 的局部窗口；RED RAM 保留上一帧黑白图作转场基准。 */
  XH_Status status = send_region(0x24u);
  if (!IsOk(status)) {
    return status;
  }
  if (options.set_border_waveform) {
    status = controller_.WriteCommandData(0x3Cu, &options.border_waveform, 1u);
    if (!IsOk(status)) {
      return status;
    }
  }
  const uint8_t ctrl1[2] = {options.update_ctrl1_a, options.update_ctrl1_b};
  status = controller_.WriteCommandData(0x21u, ctrl1, 2u);
  if (!IsOk(status)) {
    return status;
  }
  /* 2) 0x22=0xFF(Mode2 黑白 LUT)+0x20：仅此时窗口决定局部驱动范围。 */
  status = controller_.Refresh(options.update_sequence, options.timeout_ms);
  if (!IsOk(status)) {
    return status;
  }
  /* 3) 刷新完成后，把刚显示的新图写入当前窗口的 RED RAM，供下一次局部刷新作参照。 */
  if (options.update_red_baseline) {
    status = send_region(0x26u);
    if (!IsOk(status)) {
      return status;
    }
  } else {
    partial_baseline_ready_ = true;
    return XH_STATUS_OK;
  }
  /* 4) 恢复全屏 RAM 地址窗口，便于后续普通渲染/全刷。 */
  status = controller_.SetDataEntryMode(0x03u);
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                  0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  partial_baseline_ready_ = true;
  return XH_STATUS_OK;
}
#endif /* XH_YMC400300_ENABLE_PARTIAL */

XH_Status Driver_YMC400300_042EABMFGN_R::Sleep()
{
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  const XH_Status status = controller_.DeepSleep(cfg_.sleep_mode);
  if (IsOk(status)) {
    asleep_ = true;
    partial_baseline_ready_ = false;
  }
  return status;
}

XH_Status Driver_YMC400300_042EABMFGN_R::BeginLayer(XH::TEXT::v1::BitmapLayer layer)
{
  partial_baseline_ready_ = false;
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  uint8_t command = 0u;
  if (layer == XH::TEXT::v1::BitmapLayer::Primary) {
    command = 0x24u; /* BW RAM，最后取反：黑墨 bit1 → RAM 0 */
  } else if (layer == XH::TEXT::v1::BitmapLayer::Accent) {
    command = 0x26u; /* Accent RAM：彩色墨 bit1 → RAM 1 */
  } else {
    return XH_STATUS_ARG_ERR;
  }
  XH_Status status = controller_.SetDataEntryMode(0x03u);
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.SetRamArea(0u, static_cast<uint8_t>(kRamWidthBytes - 1u),
                                  0u, static_cast<uint16_t>(kHeight - 1u));
  if (!IsOk(status)) {
    return status;
  }
  status = controller_.BeginStream(command);
  if (!IsOk(status)) {
    return status;
  }
  active_layer_ = static_cast<int8_t>(layer);
  rows_written_ = 0u;
  return XH_STATUS_OK;
}

XH_Status Driver_YMC400300_042EABMFGN_R::WriteRow(uint16_t y, const uint8_t *bits,
                                                  uint32_t byte_count)
{
  if (active_layer_ < 0) {
    return XH_STATUS_STATE_ERR;
  }
  if ((bits == nullptr) || (byte_count != kRamWidthBytes)) {
    return XH_STATUS_ARG_ERR;
  }
  if (y != rows_written_) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  uint8_t mapped[kRamWidthBytes];
  if (active_layer_ == static_cast<int8_t>(XH::TEXT::v1::BitmapLayer::Primary)) {
    for (uint16_t i = 0; i < kRamWidthBytes; ++i) {
      mapped[i] = static_cast<uint8_t>(~bits[i]);
    }
  } else {
    std::memcpy(mapped, bits, kRamWidthBytes);
  }
  const XH_Status status = controller_.StreamData(mapped, kRamWidthBytes);
  if (!IsOk(status)) {
    active_layer_ = -1;
    rows_written_ = 0u;
    return status;
  }
  rows_written_++;
  return XH_STATUS_OK;
}

XH_Status Driver_YMC400300_042EABMFGN_R::EndLayer(XH::TEXT::v1::BitmapLayer layer)
{
  if (active_layer_ != static_cast<int8_t>(layer)) {
    return XH_STATUS_STATE_ERR;
  }
  const bool complete = (rows_written_ == kHeight);
  const XH_Status status = controller_.EndStream();
  active_layer_ = -1;
  rows_written_ = 0u;
  if (!IsOk(status)) {
    return status;
  }
  return complete ? XH_STATUS_OK : XH_STATUS_SIZE_ERR;
}

XH_Status Driver_YMC400300_042EABMFGN_R::Commit(bool refresh)
{
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  if (!refresh) {
    return XH_STATUS_OK;
  }
  return Refresh();
}

}  // namespace v1
}  // namespace EPD
}  // namespace XH
