/**
 * @file    test_ymc400300.cpp
 * @brief   YMC400300_042EABMFGN_R 面板驱动 + TextLib 集成主机测试（假后端）。
 */
#include "xh_driver_ymc400300_042eabmfgn_r.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" void XH_OS_v1_Delay(uint32_t ms)
{
  (void)ms;
}

using namespace XH::EPD::v1;
using namespace XH::TEXT::v1;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

constexpr uint32_t kPinCs = 0x0001u;
constexpr uint32_t kPinCs2 = 0x0002u;
constexpr uint32_t kPinDc = 0x0004u;
constexpr uint32_t kPinRst = 0x0008u;
constexpr uint32_t kPinBusy = 0x0010u;
constexpr uint32_t kPort = 0x1000u;

struct Xfer {
  std::vector<uint8_t> bytes;
  bool dc_high = false;
  bool cs_low = false;
  bool dma = false;
};

struct Fake {
  bool level_cs = true;
  bool level_cs2 = true;
  bool level_dc = true;
  bool level_rst = true;
  uint32_t now_ms = 0;
  uint32_t busy_until_ms = 0;
  bool fail_next = false;
  uint32_t dma_calls = 0;
  std::vector<Xfer> xfers;
  std::vector<std::pair<uint32_t, bool>> delays; /* (ms, rst level) */
};

bool FakeBusy(const Fake &f)
{
  return f.now_ms < f.busy_until_ms; /* active-high */
}

XH_Status FakeConfigure(void *ctx, const GpioPin &pin)
{
  (void)ctx;
  (void)pin;
  return XH_STATUS_OK;
}

void FakeWrite(void *ctx, const GpioPin &pin, bool high)
{
  Fake *f = static_cast<Fake *>(ctx);
  switch (pin.pin) {
    case kPinCs: f->level_cs = high; break;
    case kPinCs2: f->level_cs2 = high; break;
    case kPinDc: f->level_dc = high; break;
    case kPinRst: f->level_rst = high; break;
    default: break;
  }
}

bool FakeRead(void *ctx, const GpioPin &pin)
{
  Fake *f = static_cast<Fake *>(ctx);
  return (pin.pin == kPinBusy) ? FakeBusy(*f) : false;
}

XH_Status FakeSpiWrite(void *ctx, const uint8_t *data, uint32_t len, uint32_t timeout_ms)
{
  (void)timeout_ms;
  Fake *f = static_cast<Fake *>(ctx);
  if (f->fail_next) {
    f->fail_next = false;
    return XH_STATUS_FAILED;
  }
  Xfer x;
  x.bytes.assign(data, data + len);
  x.dc_high = f->level_dc;
  x.cs_low = !f->level_cs;
  f->xfers.push_back(x);
  return XH_STATUS_OK;
}

XH_Status FakeSpiWriteDma(void *ctx, const uint8_t *data, uint32_t len, uint32_t timeout_ms)
{
  Fake *f = static_cast<Fake *>(ctx);
  f->dma_calls++;
  return FakeSpiWrite(ctx, data, len, timeout_ms);
}

void FakeDelay(void *ctx, uint32_t ms)
{
  Fake *f = static_cast<Fake *>(ctx);
  f->delays.emplace_back(ms, f->level_rst);
  f->now_ms += ms;
}

GpioPin MakePin(uint32_t pin, uint32_t mode, uint32_t pull, uint32_t speed)
{
  GpioPin p{};
  p.port = reinterpret_cast<void *>(static_cast<uintptr_t>(kPort));
  p.pin = pin;
  p.mode = mode;
  p.pull = pull;
  p.speed = speed;
  return p;
}

struct Rig {
  Fake fake;
  Driver_YMC400300_042EABMFGN_R::Config cfg;

  Rig()
  {
    cfg.spi.ctx = &fake;
    cfg.spi.write = &FakeSpiWrite;
    cfg.spi.write_dma = &FakeSpiWriteDma;
    cfg.gpio.ctx = &fake;
    cfg.gpio.configure = &FakeConfigure;
    cfg.gpio.write = &FakeWrite;
    cfg.gpio.read = &FakeRead;
    cfg.cs = MakePin(kPinCs, 0x11u, 0u, 0x20u);
    cfg.cs2 = MakePin(kPinCs2, 0x11u, 0u, 0x20u);
    cfg.dc = MakePin(kPinDc, 0x11u, 0u, 0x20u);
    cfg.rst = MakePin(kPinRst, 0x11u, 0u, 0x20u);
    cfg.busy = MakePin(kPinBusy, 0x22u, 0x03u, 0x10u);
    cfg.has_cs2 = true; /* 实际板 CS2 已接 PB12：保持高，不参与单 IC 面板 */
    cfg.delay_ctx = &fake;
    cfg.delay_ms = &FakeDelay;
    cfg.busy_poll_ms = 5u;
    cfg.busy_settle_ms = 1u;
  }
};

struct CmdEntry {
  uint8_t command = 0;
  std::vector<uint8_t> data;
};

std::vector<CmdEntry> ParseCommands(const Fake &fake)
{
  std::vector<CmdEntry> out;
  for (const auto &x : fake.xfers) {
    if (x.dc_high) {
      if (!out.empty()) {
        out.back().data.insert(out.back().data.end(), x.bytes.begin(), x.bytes.end());
      }
    } else if (!x.bytes.empty()) {
      for (uint8_t b : x.bytes) {
        CmdEntry e;
        e.command = b;
        out.push_back(e);
      }
    }
  }
  return out;
}

std::vector<uint8_t> CollectRam(const Fake &fake, uint8_t command)
{
  std::vector<uint8_t> out;
  int current = -1;
  for (const auto &x : fake.xfers) {
    if (!x.dc_high) {
      current = x.bytes.empty() ? -1 : x.bytes[0];
    } else if ((current == command) && x.cs_low && (x.bytes.size() > 1u)) {
      out.insert(out.end(), x.bytes.begin(), x.bytes.end());
    }
  }
  return out;
}

bool AllEqual(const std::vector<uint8_t> &v, uint8_t value)
{
  return std::all_of(v.begin(), v.end(), [value](uint8_t b) { return b == value; });
}

bool RamBit(const std::vector<uint8_t> &ram, uint16_t x, uint16_t y)
{
  return ((ram[static_cast<uint32_t>(y) * 50u + (x >> 3)] >> (7u - (x & 7u))) & 1u) != 0u;
}

bool FindCommand(const std::vector<CmdEntry> &cmds, uint8_t command, std::vector<uint8_t> *data = nullptr)
{
  for (const auto &c : cmds) {
    if (c.command == command) {
      if (data != nullptr) {
        *data = c.data;
      }
      return true;
    }
  }
  return false;
}

void TestInitSequence()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(!display.Inited());
  CHECK(display.Clear(TextColor::White, false) == XH_STATUS_STATE_ERR);
  CHECK(display.Refresh() == XH_STATUS_STATE_ERR);
  CHECK(display.Sleep() == XH_STATUS_STATE_ERR);
  CHECK(display.Width() == 400u && display.Height() == 300u);
  CHECK(std::strcmp(display.Model(), "YMC400300_042EABMFGN_R") == 0);
  CHECK(std::strlen(Driver_YMC400300_042EABMFGN_R::Version()) > 0u);

  CHECK(display.Init() == XH_STATUS_OK);
  CHECK(display.Inited() && !display.Asleep());
  CHECK(display.Controller().Inited());
  CHECK(r.fake.level_cs && r.fake.level_cs2 && r.fake.level_dc && r.fake.level_rst);

  /* 复位高 200ms → 低 2ms → 高 200ms */
  CHECK(r.fake.delays.size() >= 3u);
  CHECK(r.fake.delays[0].first == 200u && r.fake.delays[0].second);
  CHECK(r.fake.delays[1].first == 2u && !r.fake.delays[1].second);
  CHECK(r.fake.delays[2].first == 200u && r.fake.delays[2].second);

  const auto cmds = ParseCommands(r.fake);
  CHECK(!cmds.empty() && cmds[0].command == 0x12u); /* 软复位 */
  std::vector<uint8_t> data;
  CHECK(FindCommand(cmds, 0x01u, &data) && data == std::vector<uint8_t>({0x2Bu, 0x01u, 0x00u}));
  CHECK(FindCommand(cmds, 0x3Cu, &data) && data == std::vector<uint8_t>({0x05u}));
  CHECK(FindCommand(cmds, 0x18u, &data) && data == std::vector<uint8_t>({0x80u}));
  CHECK(FindCommand(cmds, 0x11u, &data) && data == std::vector<uint8_t>({0x03u}));
  CHECK(FindCommand(cmds, 0x44u, &data) && data == std::vector<uint8_t>({0x00u, 0x31u}));
  CHECK(FindCommand(cmds, 0x45u, &data) && data == std::vector<uint8_t>({0x00u, 0x00u, 0x2Bu, 0x01u}));
  CHECK(FindCommand(cmds, 0x4Eu, &data) && data == std::vector<uint8_t>({0x00u}));
  CHECK(FindCommand(cmds, 0x4Fu, &data) && data == std::vector<uint8_t>({0x00u, 0x00u}));
  /* 初始化阶段不应触发清屏/刷新 */
  CHECK(!FindCommand(cmds, 0x22u));
  CHECK(!FindCommand(cmds, 0x20u));
  CHECK(!FindCommand(cmds, 0x24u));
  CHECK(!FindCommand(cmds, 0x26u));
  CHECK(r.fake.dma_calls == 0u);

  const size_t count = r.fake.xfers.size();
  CHECK(display.Init() == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == count); /* 幂等 */
}

void TestClearPlanes()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(display.Init() == XH_STATUS_OK);

  r.fake.xfers.clear();
  CHECK(display.Clear(TextColor::White, false) == XH_STATUS_OK);
  std::vector<uint8_t> bw = CollectRam(r.fake, 0x24u);
  std::vector<uint8_t> accent = CollectRam(r.fake, 0x26u);
  CHECK(bw.size() == 15000u && accent.size() == 15000u);
  CHECK(AllEqual(bw, 0xFFu) && AllEqual(accent, 0x00u));
  auto cmds = ParseCommands(r.fake);
  CHECK(!FindCommand(cmds, 0x22u) && !FindCommand(cmds, 0x20u));

  r.fake.xfers.clear();
  CHECK(display.Clear(TextColor::Black, false) == XH_STATUS_OK);
  CHECK(AllEqual(CollectRam(r.fake, 0x24u), 0x00u));
  CHECK(AllEqual(CollectRam(r.fake, 0x26u), 0x00u));

  r.fake.xfers.clear();
  CHECK(display.Clear(TextColor::Accent, false) == XH_STATUS_OK);
  CHECK(AllEqual(CollectRam(r.fake, 0x24u), 0xFFu));
  CHECK(AllEqual(CollectRam(r.fake, 0x26u), 0xFFu));
  /* Auto + 128B 填充块 ≥ dma_threshold(64) → 假 DMA 后端被使用 */
  CHECK(r.fake.dma_calls > 0u);
  CHECK(display.Controller().GetStats().dma_transfers == r.fake.dma_calls);

  /* 默认 refresh=true：写两层后 0x22 F7 → 0x20 并等 BUSY */
  r.fake.xfers.clear();
  r.fake.busy_until_ms = r.fake.now_ms + 18u;
  CHECK(display.Clear(TextColor::White) == XH_STATUS_OK);
  cmds = ParseCommands(r.fake);
  std::vector<uint8_t> upd;
  CHECK(FindCommand(cmds, 0x22u, &upd) && upd == std::vector<uint8_t>({0xF7u}));
  CHECK(FindCommand(cmds, 0x20u));
  CHECK(r.fake.now_ms >= 18u);
}

void TestRawLayerMappingAndErrors()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(display.Init() == XH_STATUS_OK);
  uint8_t bits[50];
  uint8_t out[50];
  std::memset(bits, 0, sizeof(bits));
  std::memset(out, 0, sizeof(out));

  CHECK(display.WriteRow(0u, bits, 50u) == XH_STATUS_STATE_ERR);
  CHECK(display.EndLayer(BitmapLayer::Primary) == XH_STATUS_STATE_ERR);
  CHECK(display.BeginLayer(BitmapLayer::Primary) == XH_STATUS_OK);
  CHECK(display.BeginLayer(BitmapLayer::Primary) == XH_STATUS_BUSY);
  CHECK(display.WriteRow(1u, bits, 50u) == XH_STATUS_OUT_OF_RANGE);
  CHECK(display.WriteRow(0u, bits, 49u) == XH_STATUS_ARG_ERR);
  CHECK(display.WriteRow(0u, nullptr, 50u) == XH_STATUS_ARG_ERR);
  CHECK(display.Commit(false) == XH_STATUS_BUSY);
  CHECK(display.Refresh() == XH_STATUS_BUSY);
  CHECK(display.Sleep() == XH_STATUS_BUSY);
  bits[0] = 0xAAu;
  CHECK(display.WriteRow(0u, bits, 50u) == XH_STATUS_OK);
  CHECK(display.EndLayer(BitmapLayer::Primary) == XH_STATUS_SIZE_ERR); /* 只写了 1 行 */
  CHECK(!display.Controller().GetStats().io_errors); /* 提前结束不是 IO 错误 */
  CHECK(r.fake.level_cs && r.fake.level_dc);

  /* 完整 Primary：RAM 0x24 应为墨 bit 取反 */
  r.fake.xfers.clear();
  CHECK(display.BeginLayer(BitmapLayer::Primary) == XH_STATUS_OK);
  for (uint16_t y = 0; y < 300u; ++y) {
    for (uint16_t i = 0; i < 50u; ++i) {
      bits[i] = static_cast<uint8_t>((i == 0u) ? 0xAAu : static_cast<uint8_t>(y + i));
    }
    CHECK(display.WriteRow(y, bits, 50u) == XH_STATUS_OK);
  }
  CHECK(display.EndLayer(BitmapLayer::Primary) == XH_STATUS_OK);
  std::vector<uint8_t> ram = CollectRam(r.fake, 0x24u);
  CHECK(ram.size() == 15000u);
  bool mapping_ok = true;
  for (uint16_t y = 0; y < 300u && mapping_ok; ++y) {
    for (uint16_t i = 0; i < 50u; ++i) {
      const uint8_t expected = static_cast<uint8_t>(~static_cast<uint8_t>((i == 0u) ? 0xAAu : static_cast<uint8_t>(y + i)));
      if (ram[static_cast<uint32_t>(y) * 50u + i] != expected) {
        mapping_ok = false;
        break;
      }
    }
  }
  CHECK(mapping_ok);
  CHECK(CollectRam(r.fake, 0x26u).empty());
  CHECK(r.fake.level_cs);

  /* 完整 Accent：RAM 0x26 应与墨 bit 同相 */
  r.fake.xfers.clear();
  CHECK(display.BeginLayer(BitmapLayer::Accent) == XH_STATUS_OK);
  for (uint16_t y = 0; y < 300u; ++y) {
    for (uint16_t i = 0; i < 50u; ++i) {
      bits[i] = static_cast<uint8_t>((y == 0u && i == 0u) ? 0xAAu : (static_cast<uint8_t>(y + i) & 0x3Fu));
    }
    CHECK(display.WriteRow(y, bits, 50u) == XH_STATUS_OK);
  }
  CHECK(display.EndLayer(BitmapLayer::Accent) == XH_STATUS_OK);
  ram = CollectRam(r.fake, 0x26u);
  CHECK(ram.size() == 15000u);
  mapping_ok = true;
  for (uint16_t y = 0; y < 300u && mapping_ok; ++y) {
    for (uint16_t i = 0; i < 50u; ++i) {
      const uint8_t expected = static_cast<uint8_t>((y == 0u && i == 0u) ? 0xAAu : (static_cast<uint8_t>(y + i) & 0x3Fu));
      if (ram[static_cast<uint32_t>(y) * 50u + i] != expected) {
        mapping_ok = false;
        break;
      }
    }
  }
  CHECK(mapping_ok);
  CHECK(CollectRam(r.fake, 0x24u).empty());
  CHECK(r.fake.level_cs);
  CHECK(display.Commit(false) == XH_STATUS_OK);
  CHECK(ParseCommands(r.fake).back().command != 0x20u);
}

void TestDmaOptional()
{
  Rig r;
  r.cfg.dma_threshold = 32u; /* 行 50 字节 ≥ 32 → Auto 走 DMA */
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(display.Init() == XH_STATUS_OK);
  r.fake.dma_calls = 0u;
  CHECK(display.Clear(TextColor::White, false) == XH_STATUS_OK);
  CHECK(r.fake.dma_calls > 0u);
  CHECK(display.Controller().GetStats().dma_transfers > 0u);

  Rig blocking;
  blocking.cfg.write_mode = SpiWriteMode::Blocking;
  blocking.cfg.dma_threshold = 1u;
  Driver_YMC400300_042EABMFGN_R d2(blocking.cfg);
  CHECK(d2.Init() == XH_STATUS_OK);
  blocking.fake.dma_calls = 0u;
  CHECK(d2.Clear(TextColor::White, false) == XH_STATUS_OK);
  CHECK(blocking.fake.dma_calls == 0u);
  CHECK(d2.Controller().GetStats().dma_transfers == 0u);
}

void TestSleepWake()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(display.Init() == XH_STATUS_OK);
  r.fake.xfers.clear();
  CHECK(display.Sleep() == XH_STATUS_OK);
  CHECK(display.Asleep());
  auto cmds = ParseCommands(r.fake);
  std::vector<uint8_t> data;
  CHECK(cmds.size() == 1u && cmds[0].command == 0x10u);
  CHECK(cmds[0].data == std::vector<uint8_t>({0x03u}));
  CHECK(display.Sleep() == XH_STATUS_STATE_ERR);
  CHECK(display.Clear(TextColor::White, false) == XH_STATUS_STATE_ERR);
  CHECK(display.Refresh() == XH_STATUS_STATE_ERR);
  CHECK(display.BeginLayer(BitmapLayer::Primary) == XH_STATUS_STATE_ERR);
  CHECK(display.Commit(false) == XH_STATUS_STATE_ERR);

  r.fake.xfers.clear();
  CHECK(display.Init() == XH_STATUS_OK);
  CHECK(display.Inited() && !display.Asleep());
  cmds = ParseCommands(r.fake);
  CHECK(!cmds.empty() && cmds[0].command == 0x12u);
  CHECK(FindCommand(cmds, 0x3Cu));
}

void TestTerminalIntegration()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  CHECK(display.Init() == XH_STATUS_OK);
  r.fake.xfers.clear();

  static Terminal tty; /* 结构体约 7.5KB，避免放在主机测试栈上只是习惯 */
  CHECK(tty.Begin(&display) == XH_STATUS_OK);
  CHECK(tty.Columns() == 50u && tty.Rows() == 33u);
  tty << "\x1b[2J\x1b[HHello \x1b[31mRED\x1b[0m";
  CHECK(tty.Present(false) == XH_STATUS_OK);

  const std::vector<uint8_t> bw = CollectRam(r.fake, 0x24u);
  const std::vector<uint8_t> accent = CollectRam(r.fake, 0x26u);
  CHECK(bw.size() == 15000u && accent.size() == 15000u);
  const Font font = Font::Builtin8x8(1u);
  const Glyph *h = font.Find('H');
  const Glyph *e = font.Find('e');
  const Glyph *red = font.Find('R');
  CHECK(h != nullptr && e != nullptr && red != nullptr);
  /* "Hello RED"：H 在格 0，e 在格 1，第一个 R 在格 6(home 列) */
  const uint8_t h_row0 = static_cast<uint8_t>(h->rows[0] >> 8);
  const uint8_t e_row0 = static_cast<uint8_t>(e->rows[0] >> 8);
  const uint8_t r_row0 = static_cast<uint8_t>(red->rows[0] >> 8);
  CHECK(bw[0] == static_cast<uint8_t>(~h_row0));
  CHECK(static_cast<uint8_t>(bw[1]) == 0xFFu);          /* 白底 */
  CHECK(static_cast<uint8_t>(accent[1]) == 0x00u);
  CHECK(static_cast<uint8_t>(bw[1]) == static_cast<uint8_t>(~e_row0));
  /* 黑字 'H' 只进 Primary，不进 Accent */
  CHECK((static_cast<uint8_t>(~bw[0]) & static_cast<uint8_t>(accent[0])) == 0u);
  /* 红字 'R'：Accent 平面有墨，Primary RAM 保持白（0xFF） */
  CHECK(accent[6] == r_row0);
  CHECK(bw[6] == 0xFFu);
  CHECK(r_row0 != 0u);
  /* 字符只占像素行 0..7；第 8 行起的其余 292 行应为空白：Primary=0xFF, Accent=0x00 */
  bool rest_ok = true;
  for (uint16_t y = 8u; y < 300u && rest_ok; ++y) {
    for (uint16_t i = 0u; i < 50u; ++i) {
      if ((bw[static_cast<uint32_t>(y) * 50u + i] != 0xFFu) ||
          (accent[static_cast<uint32_t>(y) * 50u + i] != 0x00u)) {
        rest_ok = false;
        break;
      }
    }
  }
  CHECK(rest_ok);
  auto cmds = ParseCommands(r.fake);
  CHECK(!FindCommand(cmds, 0x22u)); /* Present(false) 不刷新 */

  /* 第二次 Present(true)：两平面写完后再发 0x22 F7 → 0x20 */
  r.fake.busy_until_ms = r.fake.now_ms + 12u;
  CHECK(tty.Present(true) == XH_STATUS_OK);
  cmds = ParseCommands(r.fake);
  std::vector<uint8_t> seq;
  CHECK(FindCommand(cmds, 0x22u, &seq) && seq == std::vector<uint8_t>({0xF7u}));
  CHECK(cmds.back().command == 0x20u);
  CHECK(r.fake.now_ms >= r.fake.busy_until_ms);
  CHECK(!tty.Dirty());

  /* 文本更新 -> Present(false) -> 再次刷新可直接用已写入 RAM 的帧 */
  tty << "\r\n\x1b[33mY\x1b[0m";
  CHECK(tty.Present(false) == XH_STATUS_OK);
  CHECK(!tty.Dirty());
  CHECK(tty.Dirty() == false);
}

void TestBitmapRendering()
{
  Rig r;
  Driver_YMC400300_042EABMFGN_R display(r.cfg);
  const uint8_t mono[] = {
      0xB0u, 0x80u, /* 10110000 10 padding */
      0x4Du, 0xC0u, /* 01001101 11 padding */
      0x00u, 0x00u};
  const Driver_YMC400300_042EABMFGN_R::BitmapView mono_view{
      mono, 10u, 3u, 2u, Driver_YMC400300_042EABMFGN_R::BitmapFormat::Mono1};
  CHECK(display.DrawBitmap(13u, 27u, mono_view) == XH_STATUS_STATE_ERR);
  CHECK(display.Init() == XH_STATUS_OK);
  r.fake.xfers.clear();

  /* 非8对齐位置、非整字节宽，前景黑/背景白；refresh=false 只写RAM。 */
  CHECK(display.DrawBitmap(13u, 27u, mono_view, TextColor::Black, TextColor::White, false) ==
        XH_STATUS_OK);
  const std::vector<uint8_t> bw = CollectRam(r.fake, 0x24u);
  const std::vector<uint8_t> red = CollectRam(r.fake, 0x26u);
  CHECK(bw.size() == 15000u && red.size() == 15000u);
  CHECK(AllEqual(red, 0x00u));
  bool pixels_ok = true;
  for (uint16_t sy = 0u; sy < 300u && pixels_ok; ++sy) {
    for (uint16_t sx = 0u; sx < 400u; ++sx) {
      bool ink = false;
      if ((sx >= 13u) && (sx < 23u) && (sy >= 27u) && (sy < 30u)) {
        const uint16_t lx = static_cast<uint16_t>(sx - 13u);
        const uint16_t ly = static_cast<uint16_t>(sy - 27u);
        ink = ((mono[ly * 2u + (lx >> 3)] >> (7u - (lx & 7u))) & 1u) != 0u;
      }
      if (RamBit(bw, sx, sy) != !ink) {
        pixels_ok = false;
        break;
      }
    }
  }
  CHECK(pixels_ok);
  auto cmds = ParseCommands(r.fake);
  CHECK(!FindCommand(cmds, 0x22u));

  /* 自定义两色映射：bit1 → 红，bit0 → 黑；单像素位图验证RGB→双RAM极性与红覆盖。 */
  const uint8_t one_pixel[] = {0x80u};
  const Driver_YMC400300_042EABMFGN_R::BitmapView red_on_black{
      one_pixel, 1u, 1u, 1u, Driver_YMC400300_042EABMFGN_R::BitmapFormat::Mono1};
  r.fake.xfers.clear();
  CHECK(display.DrawBitmap(399u, 299u, red_on_black, TextColor::Accent, TextColor::Black,
                           false) == XH_STATUS_OK);
  const auto bw2 = CollectRam(r.fake, 0x24u);
  const auto red2 = CollectRam(r.fake, 0x26u);
  CHECK(RamBit(bw2, 399u, 299u) && RamBit(red2, 399u, 299u)); /* 红: BW=1,RED=1 */
  CHECK(!RamBit(bw2, 0u, 0u) && !RamBit(red2, 0u, 0u));       /* 黑底: 0,0 */

  /* Palette2：2bpp MSB-left；00白、01黑、10红、11按黑。覆盖非对齐x与跨距填充。 */
  const uint8_t palette[] = {
      0x1Bu, 0x00u, /* row0 codes 0,1,2,3,0 (last byte only top2 bits) */
      0x87u, 0x80u  /* row1 codes 2,0,1,3,2 */};
  const Driver_YMC400300_042EABMFGN_R::BitmapView rgb_view{
      palette, 5u, 2u, 2u, Driver_YMC400300_042EABMFGN_R::BitmapFormat::Palette2};
  r.fake.xfers.clear();
  CHECK(display.DrawBitmap(11u, 5u, rgb_view, TextColor::White, TextColor::Accent, false) ==
        XH_STATUS_OK);
  const auto bw3 = CollectRam(r.fake, 0x24u);
  const auto red3 = CollectRam(r.fake, 0x26u);
  static const uint8_t expected[2][5] = {{0u, 1u, 2u, 1u, 0u}, {2u, 0u, 1u, 1u, 2u}};
  pixels_ok = true;
  for (uint16_t sy = 0u; sy < 300u && pixels_ok; ++sy) {
    for (uint16_t sx = 0u; sx < 400u; ++sx) {
      uint8_t code = 0u;
      if ((sx >= 11u) && (sx < 16u) && (sy >= 5u) && (sy < 7u)) {
        const uint16_t lx = static_cast<uint16_t>(sx - 11u);
        code = expected[sy - 5u][lx];
      }
      const bool want_bw = (code != 1u);          /* 白/红=1，黑=0 */
      const bool want_red = (code == 2u);         /* 红=1 */
      if ((RamBit(bw3, sx, sy) != want_bw) || (RamBit(red3, sx, sy) != want_red)) {
        pixels_ok = false;
        break;
      }
    }
  }
  CHECK(pixels_ok);

  /* 默认 refresh=true 走正常三色全刷 F7；同时验证参数/尺寸/忙/休眠状态错误。 */
  r.fake.xfers.clear();
  r.fake.busy_until_ms = r.fake.now_ms + 10u;
  CHECK(display.DrawBitmap(0u, 0u, mono_view, TextColor::Black, TextColor::White) ==
        XH_STATUS_OK);
  cmds = ParseCommands(r.fake);
  std::vector<uint8_t> seq;
  CHECK(FindCommand(cmds, 0x22u, &seq) && seq == std::vector<uint8_t>({0xF7u}));
  CHECK(FindCommand(cmds, 0x20u));
  CHECK(r.fake.now_ms >= r.fake.busy_until_ms);

  Driver_YMC400300_042EABMFGN_R::BitmapView bad = mono_view;
  bad.pixels = nullptr;
  CHECK(display.DrawBitmap(0u, 0u, bad) == XH_STATUS_ARG_ERR);
  bad = mono_view;
  bad.width = 0u;
  CHECK(display.DrawBitmap(0u, 0u, bad) == XH_STATUS_ARG_ERR);
  bad = mono_view;
  CHECK(display.DrawBitmap(391u, 0u, bad) == XH_STATUS_ARG_ERR);
  bad = mono_view;
  bad.stride = 1u;
  CHECK(display.DrawBitmap(0u, 0u, bad) == XH_STATUS_SIZE_ERR);
  bad = mono_view;
  bad.format = static_cast<Driver_YMC400300_042EABMFGN_R::BitmapFormat>(9u);
  CHECK(display.DrawBitmap(0u, 0u, bad) == XH_STATUS_ARG_ERR);
  CHECK(display.DrawBitmap(0u, 0u, mono_view, static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  bad = rgb_view;
  bad.stride = 1u;
  CHECK(display.DrawBitmap(0u, 0u, bad) == XH_STATUS_SIZE_ERR);

  CHECK(display.BeginLayer(BitmapLayer::Primary) == XH_STATUS_OK);
  CHECK(display.DrawBitmap(0u, 0u, mono_view) == XH_STATUS_BUSY);
  CHECK(display.EndLayer(BitmapLayer::Primary) == XH_STATUS_SIZE_ERR);
  CHECK(display.Sleep() == XH_STATUS_OK);
  CHECK(display.DrawBitmap(0u, 0u, mono_view) == XH_STATUS_STATE_ERR);
}

}  // namespace

int main()
{
  TestInitSequence();
  TestClearPlanes();
  TestRawLayerMappingAndErrors();
  TestDmaOptional();
  TestSleepWake();
  TestTerminalIntegration();
  TestBitmapRendering();
  if (g_failures == 0) {
    std::printf("test_ymc400300: ALL PASS\n");
    return 0;
  }
  std::printf("test_ymc400300: %d FAILURE(S)\n", g_failures);
  return 1;
}
