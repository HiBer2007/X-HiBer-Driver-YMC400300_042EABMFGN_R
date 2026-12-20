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
  if (!inited_ || asleep_) {
    return XH_STATUS_STATE_ERR;
  }
  if (active_layer_ >= 0) {
    return XH_STATUS_BUSY;
  }
  return controller_.Refresh(cfg_.refresh_sequence, cfg_.refresh_timeout_ms);
}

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
  }
  return status;
}

XH_Status Driver_YMC400300_042EABMFGN_R::BeginLayer(XH::TEXT::v1::BitmapLayer layer)
{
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
