#include "HalOled.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <Logging.h>
#include <Print.h>
#include <SPI.h>
#include <soc/gpio_struct.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

HalOled halOled;

namespace {
constexpr uint32_t SSD1322_SPI_HZ = 10000000;
constexpr uint32_t SSD1362_SPI_HZ = 10000000;
constexpr uint32_t SH1122_SPI_HZ = 2000000;
// 256x64 panel sits centered in SSD1322 480-pixel GRAM: col [28..91] = 64 cols * 4 px = 256 px.
constexpr uint8_t SSD1322_COL_START = 0x1C;
constexpr uint8_t SSD1322_COL_END = 0x5B;
constexpr uint8_t SSD1322_ROW_START = 0x00;
constexpr uint8_t SSD1322_ROW_END = 0x3F;
constexpr size_t OLED_FB_BYTES = (HalOled::OLED_W / 2) * HalOled::OLED_H;  // 8192

uint8_t txBuf[OLED_FB_BYTES];
uint8_t prevTxBuf[OLED_FB_BYTES];

struct Sh1122DrivePreset {
  uint8_t ad;
  uint8_t d5;
  uint8_t d9;
  uint8_t db;
  uint8_t dc;
  uint8_t vsl;
  uint8_t contrast;
  const char* name;
};

constexpr Sh1122DrivePreset kSh1122Presets[HalOled::DRIVE_MODE_COUNT] = {
    {0x8F, 0x50, 0x28, 0x3F, 0x1A, 0x30, 0xFF, "boost"},
    {0x8F, 0x30, 0x2F, 0x3F, 0x10, 0x30, 0xFF, "pumpmax"},
    {0x80, 0x50, 0x22, 0x35, 0x35, 0x32, 0xFF, "ext16v"},
    {0x8F, 0x50, 0x22, 0x35, 0x35, 0x32, 0xFF, "standard"}
};

struct Ssd1362DrivePreset {
  uint8_t iref;
  uint8_t phase;
  uint8_t clk;
  uint8_t prechg2;
  uint8_t prechgV;
  uint8_t vcomh;
  uint8_t contrast;
  const char* name;
};

// Default SSD1362 drive parameters per controller datasheet:
// 0xAD 0x8E (external IREF), 0xB1 0x22 (MUX phase), 0xB3 0xA0 (DCLK),
// 0xB6 0x04, 0xBC 0x1F, 0xBD 0x01, 0xBE 0x07, 0xAB 0x01, 0xB9, 0x81 0xFF.
constexpr Ssd1362DrivePreset kSsd1362Presets[HalOled::DRIVE_MODE_COUNT] = {
    {0x8E, 0x22, 0xA0, 0x04, 0x1F, 0x07, 0xFF, "default"},
    {0x8E, 0x22, 0xF0, 0x04, 0x1F, 0x07, 0xFF, "fastclk"},
    {0x9E, 0x22, 0xA0, 0x04, 0x1F, 0x07, 0xFF, "iref9e"},
    {0x8E, 0x22, 0xA0, 0x04, 0x1F, 0x07, 0x7F, "lowpwr"}
};

const char* controllerName(const uint8_t ctrlKind) {
  switch (ctrlKind) {
    case 1:
      return "SH1122";
    case 2:
      return "SSD1362";
    default:
      return "SSD1322";
  }
}

const char* presetName(const uint8_t ctrlKind, const uint8_t mode) {
  const uint8_t idx = mode < HalOled::DRIVE_MODE_COUNT ? mode : 0;
  return (ctrlKind == 2) ? kSsd1362Presets[idx].name : kSh1122Presets[idx].name;
}

bool hasPrevFrame = false;

constexpr uint8_t kBrightLevel = 0x0F;
constexpr uint8_t kDimLevel = 0x0B;
}  // namespace

static inline void waitCycles(const uint32_t cycles) {
  uint32_t start = 0;
  __asm__ __volatile__("rsr %0, ccount" : "=a"(start));
  while (true) {
    uint32_t now = 0;
    __asm__ __volatile__("rsr %0, ccount" : "=a"(now));
    if (static_cast<uint32_t>(now - start) >= cycles) break;
  }
}

static inline uint32_t spiHalfCycles() {
  // Maintain ~1.6-1.9 MHz SCLK across 240 MHz active and 80 MHz power-save clocks.
  return (getCpuFrequencyMhz() >= 160) ? 64u : 24u;
}

static inline void txFastBitBangByte(const uint32_t sclkBit, const uint32_t mosiBit, const bool cpolHigh,
                                     const uint32_t halfCyc, const uint8_t b) {
  for (int bit = 7; bit >= 0; --bit) {
    if ((b >> bit) & 1u) {
      GPIO.out_w1ts = mosiBit;
    } else {
      GPIO.out_w1tc = mosiBit;
    }
    if (cpolHigh) {
      GPIO.out_w1tc = sclkBit;
      waitCycles(halfCyc);
      GPIO.out_w1ts = sclkBit;
      waitCycles(halfCyc);
    } else {
      waitCycles(std::max<uint32_t>(1u, halfCyc / 4u));
      GPIO.out_w1ts = sclkBit;
      waitCycles(halfCyc);
      GPIO.out_w1tc = sclkBit;
      waitCycles(halfCyc);
    }
  }
}

void HalOled::beginXfer() {
  if (_useBitBang) {
    digitalWrite(_sclk, (_spiMode == SPI_MODE3) ? HIGH : LOW);
  } else if (_spi) {
    _spi->beginTransaction(SPISettings(_spiHz, MSBFIRST, _spiMode));
  }
}

void HalOled::endXfer() {
  if (!_useBitBang && _spi) {
    _spi->endTransaction();
  }
}

void HalOled::txByte(const uint8_t b) {
  if (_useBitBang) {
    const bool cpolHigh = (_spiMode == SPI_MODE3);
    if (_sclk >= 0 && _sclk < 32 && _mosi >= 0 && _mosi < 32) {
      txFastBitBangByte(1UL << _sclk, 1UL << _mosi, cpolHigh, spiHalfCycles(), b);
      return;
    }
    for (int bit = 7; bit >= 0; --bit) {
      digitalWrite(_mosi, (b >> bit) & 1u ? HIGH : LOW);
      if (cpolHigh) {
        digitalWrite(_sclk, LOW);
        delayMicroseconds(1);
        digitalWrite(_sclk, HIGH);
        delayMicroseconds(1);
      } else {
        digitalWrite(_sclk, HIGH);
        delayMicroseconds(1);
        digitalWrite(_sclk, LOW);
        delayMicroseconds(1);
      }
    }
  } else if (_spi) {
    _spi->transfer(b);
  }
}

void HalOled::txBufBytes(const uint8_t* data, const size_t len) {
  if (_useBitBang) {
    if (_sclk >= 0 && _sclk < 32 && _mosi >= 0 && _mosi < 32) {
      const uint32_t sclkBit = 1UL << _sclk;
      const uint32_t mosiBit = 1UL << _mosi;
      const bool cpolHigh = (_spiMode == SPI_MODE3);
      const uint32_t halfCyc = spiHalfCycles();
      for (size_t i = 0; i < len; ++i) {
        txFastBitBangByte(sclkBit, mosiBit, cpolHigh, halfCyc, data[i]);
      }
      return;
    }
    for (size_t i = 0; i < len; ++i) {
      txByte(data[i]);
    }
  } else if (_spi) {
    _spi->writeBytes(data, len);
  }
}

void HalOled::writeCmd(const uint8_t cmd) {
  digitalWrite(_dc, LOW);
  digitalWrite(_cs, LOW);
  txByte(cmd);
  digitalWrite(_cs, HIGH);
}

void HalOled::writeData(const uint8_t data) {
  digitalWrite(_dc, HIGH);
  digitalWrite(_cs, LOW);
  txByte(data);
  digitalWrite(_cs, HIGH);
}

void HalOled::writeCmdData(const uint8_t cmd, const uint8_t d0) {
  writeCmd(cmd);
  writeData(d0);
}

void HalOled::writeCmdData2(const uint8_t cmd, const uint8_t d0, const uint8_t d1) {
  writeCmd(cmd);
  writeData(d0);
  writeData(d1);
}

void HalOled::writeCmdArg(const uint8_t cmd, const uint8_t arg) {
  digitalWrite(_dc, LOW);
  digitalWrite(_cs, LOW);
  txByte(cmd);
  txByte(arg);
  digitalWrite(_cs, HIGH);
}

void HalOled::writeCmdArg2(const uint8_t cmd, const uint8_t a0, const uint8_t a1) {
  digitalWrite(_dc, LOW);
  digitalWrite(_cs, LOW);
  txByte(cmd);
  txByte(a0);
  txByte(a1);
  digitalWrite(_cs, HIGH);
}

void HalOled::setWindow(const uint8_t colStart, const uint8_t colEnd, const uint8_t rowStart, const uint8_t rowEnd) {
  writeCmdData2(0x15, colStart, colEnd);
  writeCmdData2(0x75, rowStart, rowEnd);
}

void HalOled::clearGram() {
  if (_ctrlKind == CTRL_SSD1322) {
    static uint8_t zeros[240] = {};
    beginXfer();
    setWindow(0x00, 0x77, 0x00, 0x7F);
    writeCmd(0x5C);
    digitalWrite(_dc, HIGH);
    digitalWrite(_cs, LOW);
    for (int row = 0; row < 128; ++row) {
      txBufBytes(zeros, sizeof(zeros));
    }
    digitalWrite(_cs, HIGH);
    endXfer();
  } else {
    memset(txBuf, 0, sizeof(txBuf));
    flushDiagnosticBuffer(_ctrlKind);
  }
  memset(prevTxBuf, 0, sizeof(prevTxBuf));
  hasPrevFrame = false;
}

bool HalOled::begin() {
  const auto& cfg = BoardConfig::ACTIVE.oled;
  if ((cfg.controller != BoardConfig::OledController::Ssd1322 &&
       cfg.controller != BoardConfig::OledController::Sh1122 &&
       cfg.controller != BoardConfig::OledController::Ssd1362) ||
      cfg.sclk < 0 || cfg.mosi < 0 || cfg.cs < 0 || cfg.dc < 0 || cfg.rst < 0) {
    _present = false;
    return false;
  }

  switch (cfg.controller) {
    case BoardConfig::OledController::Sh1122:
      _ctrlKind = CTRL_SH1122;
      _spiHz = SH1122_SPI_HZ;
      _spiMode = SPI_MODE3;
      _useBitBang = true;
      break;
    case BoardConfig::OledController::Ssd1362:
      _ctrlKind = CTRL_SSD1362;
      _spiHz = SSD1362_SPI_HZ;
      _spiMode = SPI_MODE0;
      _useBitBang = false;
      break;
    default:
      _ctrlKind = CTRL_SSD1322;
      _spiHz = SSD1322_SPI_HZ;
      _spiMode = SPI_MODE0;
      _useBitBang = false;
      break;
  }
  _debugFreeze = false;
  _sclk = cfg.sclk;
  _mosi = cfg.mosi;
  _cs = cfg.cs;
  _dc = cfg.dc;
  _rst = cfg.rst;
  _width = cfg.width > 0 ? cfg.width : OLED_W;
  _height = cfg.height > 0 ? cfg.height : OLED_H;

#ifdef HSPI
  static SPIClass oledSpi(HSPI);
#else
  static SPIClass oledSpi(SPI3_HOST);
#endif
  _spi = &oledSpi;
  if (_useBitBang) {
    pinMode(_sclk, OUTPUT);
    pinMode(_mosi, OUTPUT);
    digitalWrite(_sclk, (_spiMode == SPI_MODE3) ? HIGH : LOW);
    digitalWrite(_mosi, LOW);
  } else {
    _spi->begin(_sclk, -1, _mosi, -1);
  }

  pinMode(_cs, OUTPUT);
  digitalWrite(_cs, HIGH);
  pinMode(_dc, OUTPUT);
  digitalWrite(_dc, HIGH);
  pinMode(_rst, OUTPUT);
  digitalWrite(_rst, HIGH);
  delay(10);
  digitalWrite(_rst, LOW);
  delay(_ctrlKind == CTRL_SSD1362 ? 100 : 20);
  digitalWrite(_rst, HIGH);
  delay(_ctrlKind == CTRL_SSD1362 ? 100 : 50);

  beginXfer();
  initControllerRegisters(_ctrlKind, _driveMode, false, _ctrlKind == CTRL_SH1122);
  endXfer();
  if (_ctrlKind == CTRL_SH1122) {
    delay(80);  // Allow SH1122 internal DC-DC pump to charge VPP caps
  }

  clearGram();
  if (_ctrlKind != CTRL_SH1122) {
    beginXfer();
    writeCmd(0xAF);
    endXfer();
  }

  _present = true;
  _displayOn = true;
  LOG_INF("OLED", "%s %ux%u initialized (SCLK=%d MOSI=%d CS=%d DC=%d RST=%d)", controllerName(_ctrlKind), _width,
          _height, _sclk, _mosi, _cs, _dc, _rst);
  return true;
}

void HalOled::setPower(const bool on) {
  if (!_present || (!_spi && !_useBitBang) || _displayOn == on) return;
  beginXfer();
  writeCmd(on ? 0xAF : 0xAE);
  endXfer();
  _displayOn = on;
  if (!on) {
    hasPrevFrame = false;
  }
}

void HalOled::setContrast(const uint8_t contrast, const uint8_t masterContrast) {
  if (!_present || (!_spi && !_useBitBang)) return;
  const uint8_t clampedMaster = masterContrast > 0x0F ? 0x0F : masterContrast;
  if (_contrast == contrast && _masterContrast == clampedMaster) return;
  _contrast = contrast;
  _masterContrast = clampedMaster;
  beginXfer();
  if (_ctrlKind == CTRL_SH1122 || _ctrlKind == CTRL_SSD1362) {
    const uint8_t rawLevel = static_cast<uint8_t>(std::clamp<int>(clampedMaster * 16 + (contrast >> 4), 48, 255));
    const uint8_t baseMax = (_ctrlKind == CTRL_SSD1362) ? kSsd1362Presets[_driveMode].contrast : 0xFF;
    const uint8_t scaled =
        static_cast<uint8_t>(std::clamp<int>((static_cast<int>(rawLevel) * baseMax + 127) / 255, 24, 255));
    writeCmdArg(0x81, scaled);
  } else {
    writeCmdData(0xC1, _contrast);
    writeCmdData(0xC7, _masterContrast);
  }
  endXfer();
}

void HalOled::flushDiagnosticBuffer(const uint8_t ctrlKind) {
  beginXfer();
  if (ctrlKind == 1) {  // SH1122
    for (uint8_t r = 0; r < OLED_H; ++r) {
      writeCmdArg(0xB0, r);
      writeCmd(0x00);
      writeCmd(0x10);

      digitalWrite(_dc, HIGH);
      digitalWrite(_cs, LOW);
      txBufBytes(&txBuf[static_cast<size_t>(r) * (OLED_W / 2)], OLED_W / 2);
      digitalWrite(_cs, HIGH);
    }
  } else if (ctrlKind == 2) {  // SSD1362 (all command args use DC=0)
    writeCmdArg2(0x15, 0x00, 0x7F);
    writeCmdArg2(0x75, 0x00, 0x3F);
    digitalWrite(_dc, HIGH);
    digitalWrite(_cs, LOW);
    txBufBytes(txBuf, sizeof(txBuf));
    digitalWrite(_cs, HIGH);
  } else {  // SSD1322
    setWindow(SSD1322_COL_START, SSD1322_COL_END, SSD1322_ROW_START, SSD1322_ROW_END);
    writeCmd(0x5C);
    digitalWrite(_dc, HIGH);
    digitalWrite(_cs, LOW);
    txBufBytes(txBuf, sizeof(txBuf));
    digitalWrite(_cs, HIGH);
  }
  endXfer();
}

void HalOled::presentMonoPlanes(const uint8_t* brightPlane, const uint8_t* dimPlane, const uint16_t srcStrideBytes,
                                const bool flipped180, const bool forceFlush) {
  if (!_present || (!_spi && !_useBitBang) || !brightPlane || _debugFreeze) return;
  if (!_displayOn) setPower(true);

  const auto samplePixel = [&](const int sx, const int sy) -> uint8_t {
    const uint32_t idx = static_cast<uint32_t>(sy) * srcStrideBytes + (sx >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (sx & 7));
    if ((brightPlane[idx] & mask) == 0) return kBrightLevel;
    if (dimPlane && (dimPlane[idx] & mask) == 0) return kDimLevel;
    return 0;
  };

  size_t outIdx = 0;
  for (int y = 0; y < OLED_H; ++y) {
    const int sy = flipped180 ? (OLED_H - 1 - y) : y;
    // SH1122 with 0xA0+0xC0 needs horizontal mirror when upright; SSD1362 (0xA0=0xC3) and SSD1322 are natural L->R.
    const bool mirrorX = (_ctrlKind == CTRL_SH1122) ? !flipped180 : flipped180;
    if (!mirrorX && dimPlane == nullptr) {
      const uint8_t* row = brightPlane + static_cast<uint32_t>(sy) * srcStrideBytes;
      for (int bx = 0; bx < OLED_W / 8; ++bx) {
        const uint8_t inv = static_cast<uint8_t>(~row[bx]);
        txBuf[outIdx++] = ((inv & 0x80u) ? (kBrightLevel << 4) : 0) | ((inv & 0x40u) ? kBrightLevel : 0);
        txBuf[outIdx++] = ((inv & 0x20u) ? (kBrightLevel << 4) : 0) | ((inv & 0x10u) ? kBrightLevel : 0);
        txBuf[outIdx++] = ((inv & 0x08u) ? (kBrightLevel << 4) : 0) | ((inv & 0x04u) ? kBrightLevel : 0);
        txBuf[outIdx++] = ((inv & 0x02u) ? (kBrightLevel << 4) : 0) | ((inv & 0x01u) ? kBrightLevel : 0);
      }
    } else if (!mirrorX) {
      const uint8_t* bRow = brightPlane + static_cast<uint32_t>(sy) * srcStrideBytes;
      const uint8_t* dRow = dimPlane + static_cast<uint32_t>(sy) * srcStrideBytes;
      for (int bx = 0; bx < OLED_W / 8; ++bx) {
        const uint8_t bInv = static_cast<uint8_t>(~bRow[bx]);
        const uint8_t dInv = static_cast<uint8_t>(~dRow[bx]);
        for (int shift = 6; shift >= 0; shift -= 2) {
          const uint8_t hi =
              ((bInv >> (shift + 1)) & 1u) ? kBrightLevel : (((dInv >> (shift + 1)) & 1u) ? kDimLevel : 0);
          const uint8_t lo = ((bInv >> shift) & 1u) ? kBrightLevel : (((dInv >> shift) & 1u) ? kDimLevel : 0);
          txBuf[outIdx++] = static_cast<uint8_t>((hi << 4) | lo);
        }
      }
    } else {
      for (int x = 0; x < OLED_W; x += 2) {
        const uint8_t left = samplePixel(OLED_W - 1 - x, sy);
        const uint8_t right = samplePixel(OLED_W - 2 - x, sy);
        txBuf[outIdx++] = static_cast<uint8_t>((left << 4) | right);
      }
    }
  }

  uint32_t nz = 0;
  for (size_t i = 0; i < sizeof(txBuf); ++i) {
    if (txBuf[i] != 0) ++nz;
  }
  _lastNonZeroBytes = nz;

  if (!forceFlush && hasPrevFrame && memcmp(txBuf, prevTxBuf, sizeof(txBuf)) == 0) {
    return;
  }
  memcpy(prevTxBuf, txBuf, sizeof(txBuf));
  hasPrevFrame = true;
  if (_presentCount == 0 && nz > 0) {
    LOG_INF("OLED", "First non-zero frame pushed: %lu / %u bytes", static_cast<unsigned long>(nz),
            static_cast<unsigned>(sizeof(txBuf)));
  }
  ++_presentCount;

  flushDiagnosticBuffer(_ctrlKind);
}

void HalOled::debugRunCommand(const char* args, Print& out) {
  if (!args) args = "STATUS";
  while (*args == ' ') ++args;

  char op[24] = {};
  char a1[24] = {};
  int a2 = 0;
  int a3 = 0;
  int a4 = 0;
  const int n = sscanf(args, "%23s %23s %d %d %d", op, a1, &a2, &a3, &a4);
  if (n < 1 || strcmp(op, "STATUS") == 0) {
    out.printf("OLED present=%d on=%d ctrl=%s mode=%u drv=%u(%s) bb=%d freeze=%d pins=(%d,%d,%d,%d,%d) frames=%lu nz=%lu\n",
               _present ? 1 : 0, _displayOn ? 1 : 0, controllerName(_ctrlKind), _spiMode, _driveMode,
               presetName(_ctrlKind, _driveMode), _useBitBang ? 1 : 0, _debugFreeze ? 1 : 0, _sclk, _mosi, _cs, _dc, _rst,
               static_cast<unsigned long>(_presentCount), static_cast<unsigned long>(_lastNonZeroBytes));
    return;
  }

  if (strcmp(op, "PRESET") == 0 && n >= 2) {
    const int m = atoi(a1);
    if (m < 0 || m >= DRIVE_MODE_COUNT) {
      out.printf("OLED_PRESET_ERR: valid 0..%u\n", DRIVE_MODE_COUNT - 1);
      return;
    }
    setDriveMode(static_cast<uint8_t>(m));
    out.printf("OLED_PRESET=%u(%s)\n", _driveMode, presetName(_ctrlKind, _driveMode));
    return;
  }

  if (strcmp(op, "LIVE") == 0) {
    _debugFreeze = false;
    hasPrevFrame = false;
    out.println("OLED_LIVE_OK");
    return;
  }

  if (strcmp(op, "INV") == 0 && n >= 2) {
    const bool inv = (atoi(a1) != 0);
    _debugFreeze = true;
    beginXfer();
    const uint8_t normCmd = (_ctrlKind == CTRL_SSD1362) ? 0xA4 : 0xA6;
    writeCmd(inv ? 0xA7 : normCmd);
    endXfer();
    out.printf("OLED_INV=%d\n", inv ? 1 : 0);
    return;
  }

  if (strcmp(op, "DUMP") == 0) {
    for (int y = 0; y < OLED_H; y += 2) {
      char line[129];
      for (int bx = 0; bx < 128; ++bx) {
        const uint8_t b = txBuf[static_cast<size_t>(y) * 128 + bx];
        const uint8_t hi = b >> 4;
        const uint8_t lo = b & 0x0F;
        const uint8_t m = std::max(hi, lo);
        line[bx] = (m >= 10) ? '#' : (m > 0 ? '.' : ' ');
      }
      line[128] = '\0';
      out.printf("%02d|%s|\n", y, line);
    }
    return;
  }

  if (strcmp(op, "SCAN") == 0 && n >= 3) {
    const int seg = atoi(a1);
    const int com = a2;
    beginXfer();
    writeCmd(seg ? 0xA1 : 0xA0);
    writeCmd(com ? 0xC8 : 0xC0);
    endXfer();
    hasPrevFrame = false;
    out.printf("OLED_SCAN seg=%s com=%s\n", seg ? "A1" : "A0", com ? "C8" : "C0");
    return;
  }

  if (strcmp(op, "TUNE") == 0) {
    char b1[24] = {}, b2[24] = {}, b3[24] = {}, b4[24] = {}, b5[24] = {}, b6[24] = {}, b7[24] = {};
    const int parsed = sscanf(args, "%*s %23s %23s %23s %23s %23s %23s %23s", b1, b2, b3, b4, b5, b6, b7);
    if (parsed >= 5) {
      const uint8_t regAd = static_cast<uint8_t>(strtoul(b1, nullptr, 16));
      const uint8_t regDb = static_cast<uint8_t>(strtoul(b2, nullptr, 16));
      const uint8_t regDc = static_cast<uint8_t>(strtoul(b3, nullptr, 16));
      const uint8_t regD9 = static_cast<uint8_t>(strtoul(b4, nullptr, 16));
      const uint8_t regD5 = static_cast<uint8_t>(strtoul(b5, nullptr, 16));
      const uint8_t regCon = (parsed >= 6) ? static_cast<uint8_t>(strtoul(b6, nullptr, 16)) : 0xFF;
      const uint8_t regVsl = (parsed >= 7) ? static_cast<uint8_t>(strtoul(b7, nullptr, 16)) : 0x32;
      beginXfer();
      writeCmd(0xAE);  // SH1122 requires Display OFF before updating 0xAD DC-DC mode
      writeCmdArg(0xAD, regAd);
      writeCmdArg(0xDB, regDb);
      writeCmdArg(0xDC, regDc);
      writeCmdArg(0xD9, regD9);
      writeCmdArg(0xD5, regD5);
      writeCmd(regVsl);
      writeCmdArg(0x81, regCon);
      writeCmd(0xA4);
      writeCmd(0xAF);
      endXfer();
      delay(30);
      _contrast = regCon;
      _masterContrast = 0x0F;
      _displayOn = true;
      hasPrevFrame = false;
      out.printf("OLED_TUNE AD=%02X DB=%02X DC=%02X D9=%02X D5=%02X VSL=%02X CON=%02X\n",
                 regAd, regDb, regDc, regD9, regD5, regVsl, regCon);
      return;
    }
  }

  if (strcmp(op, "PINSCAN") == 0) {
    constexpr int8_t kProbePins[5] = {3, 43, 44, 45, 46};
    for (int8_t p : kProbePins) {
      pinMode(p, INPUT);
      delay(1);
      const int raw = digitalRead(p);
      pinMode(p, INPUT_PULLUP);
      delay(2);
      const int pu = digitalRead(p);
      pinMode(p, INPUT_PULLDOWN);
      delay(2);
      const int pd = digitalRead(p);
      pinMode(p, INPUT);
      out.printf("PIN %d raw=%d pu=%d pd=%d\n", p, raw, pu, pd);
    }
    return;
  }

  if (strcmp(op, "GPIO") == 0 && n >= 3) {
    const int pin = atoi(a1);
    if (pin != 3 && pin != 43 && pin != 44 && pin != 45 && pin != 46) {
      out.println("OLED_GPIO_ERR: allowed pins 3,43,44,45,46");
      return;
    }
    if (a2 < 0) {
      pinMode(pin, INPUT);
      out.printf("OLED_GPIO %d=INPUT\n", pin);
    } else {
      pinMode(pin, OUTPUT);
      digitalWrite(pin, a2 ? HIGH : LOW);
      out.printf("OLED_GPIO %d=%d\n", pin, a2 ? 1 : 0);
    }
    return;
  }

  if (strcmp(op, "ALLON") == 0 || strcmp(op, "FILL") == 0) {
    if (!_present) {
      out.println("OLED_ERR: not present");
      return;
    }
    const bool isAllOn = (strcmp(op, "ALLON") == 0);
    uint8_t ctrlKind = _ctrlKind;
    if (n >= 2) {
      if (strcasecmp(a1, "sh1122") == 0) ctrlKind = CTRL_SH1122;
      else if (strcasecmp(a1, "ssd1362") == 0) ctrlKind = CTRL_SSD1362;
      else if (strcasecmp(a1, "ssd1322") == 0) ctrlKind = CTRL_SSD1322;
    }
    const uint8_t reqMode = (n >= 3 && a2 == 3) ? SPI_MODE3 : SPI_MODE0;
    const bool reqBb = (n >= 4 && a3 != 0);
    const bool reqDcDc = (n >= 5 && a4 != 0);

    _debugFreeze = true;
    _spiMode = reqMode;
    if (reqBb != _useBitBang) {
      if (reqBb) {
        if (_spi) _spi->end();
        pinMode(_sclk, OUTPUT);
        pinMode(_mosi, OUTPUT);
      } else {
        if (_spi) _spi->begin(_sclk, -1, _mosi, -1);
      }
      _useBitBang = reqBb;
    }
    if (_useBitBang) {
      digitalWrite(_sclk, (_spiMode == SPI_MODE3) ? HIGH : LOW);
    }

    digitalWrite(_cs, HIGH);
    digitalWrite(_dc, HIGH);
    digitalWrite(_rst, HIGH);
    delay(5);
    digitalWrite(_rst, LOW);
    delay(20);
    digitalWrite(_rst, HIGH);
    delay(50);

    beginXfer();
    initControllerRegisters(ctrlKind, reqDcDc ? 0 : 2, isAllOn, true);
    endXfer();

    if (!isAllOn) {
      for (int y = 0; y < OLED_H; ++y) {
        for (int bx = 0; bx < OLED_W / 2; ++bx) {
          const bool border = (y < 2 || y >= OLED_H - 2 || bx < 1 || bx >= OLED_W / 2 - 1);
          const bool check = (((bx / 4) + (y / 8)) & 1) == 0;
          txBuf[static_cast<size_t>(y) * (OLED_W / 2) + bx] = (border || check) ? 0xFF : 0x00;
        }
      }
      flushDiagnosticBuffer(ctrlKind);
    }
    _displayOn = true;
    out.printf("OLED_%s ctrl=%s mode=%u bb=%d dcdc=%d\n", isAllOn ? "ALLON" : "FILL", controllerName(ctrlKind),
               _spiMode, _useBitBang ? 1 : 0, reqDcDc ? 1 : 0);
    return;
  }

  out.println(
      "OLED_CMD: STATUS | PRESET <0..3> | LIVE | PINSCAN | GPIO <3|45|46> <0|1|-1> | ALLON <sh1122|ssd1322|ssd1362> <0|3> "
      "<0|1> <0|1> | FILL ...");
}

void HalOled::initControllerRegisters(const uint8_t ctrlKind, const uint8_t mode, const bool allOn, const bool turnOn) {
  if (ctrlKind == CTRL_SH1122) {
    writeCmd(0xAE);
    writeCmdArg(0xB0, 0x00);
    writeCmd(0x40);
    writeCmdArg(0x81, 0xFF);
    writeCmd(0xA0);
    writeCmd(0xC0);
    writeCmd(0xA6);
    writeCmdArg(0xA8, 0x3F);
    writeCmdArg(0xD3, 0x00);
    applyDriveRegisters(CTRL_SH1122, mode);
    writeCmd(allOn ? 0xA5 : 0xA4);
  } else if (ctrlKind == CTRL_SSD1362) {
    writeCmdArg(0xFD, 0x12);
    writeCmd(0xAE);
    writeCmdArg(0x23, 0x00);
    writeCmdArg2(0x15, 0x00, 0x7F);
    writeCmdArg2(0x75, 0x00, 0x3F);
    writeCmdArg(0xA0, 0xC3);
    writeCmdArg(0xA1, 0x00);
    writeCmdArg(0xA2, 0x00);
    writeCmd(allOn ? 0xA5 : 0xA4);
    writeCmdArg(0xA8, 0x3F);
    writeCmdArg(0xAB, 0x01);
    writeCmd(0xB9);
    writeCmdArg(0xBD, 0x01);
    applyDriveRegisters(CTRL_SSD1362, mode);
  } else {
    writeCmdData(0xFD, 0x12);
    writeCmd(0xAE);
    writeCmdData(0xB3, 0x91);
    writeCmdData(0xCA, 0x3F);
    writeCmdData(0xA2, 0x00);
    writeCmdData(0xA1, 0x00);
    writeCmdData2(0xA0, 0x14, 0x11);
    writeCmdData(0xB5, 0x00);
    writeCmdData(0xAB, 0x01);
    writeCmdData2(0xB4, 0xA0, 0xFD);
    writeCmdData(0xC1, _contrast);
    writeCmdData(0xC7, _masterContrast);
    writeCmd(0xB9);
    writeCmdData(0xB1, 0xE2);
    writeCmdData2(0xD1, 0x82, 0x20);
    writeCmdData(0xBB, 0x1F);
    writeCmdData(0xB6, 0x08);
    writeCmdData(0xBE, 0x07);
    writeCmd(0xA6);
    writeCmd(allOn ? 0xA5 : 0xA9);
  }
  if (turnOn) {
    writeCmd(0xAF);
  }
}

void HalOled::applyDriveRegisters(const uint8_t ctrlKind, const uint8_t mode) {
  const uint8_t idx = mode < DRIVE_MODE_COUNT ? mode : 0;
  _driveMode = idx;
  if (ctrlKind == CTRL_SH1122) {
    const auto& p = kSh1122Presets[idx];
    writeCmdArg(0xAD, p.ad);
    writeCmdArg(0xD5, p.d5);
    writeCmdArg(0xD9, p.d9);
    writeCmdArg(0xDB, p.db);
    writeCmdArg(0xDC, p.dc);
    writeCmd(p.vsl);
    _contrast = p.contrast;
    writeCmdArg(0x81, _contrast);
  } else if (ctrlKind == CTRL_SSD1362) {
    const auto& p = kSsd1362Presets[idx];
    writeCmdArg(0xFD, 0x12);
    writeCmdArg(0xAD, p.iref);
    writeCmdArg(0xB1, p.phase);
    writeCmdArg(0xB3, p.clk);
    writeCmdArg(0xB6, p.prechg2);
    writeCmdArg(0xBC, p.prechgV);
    writeCmdArg(0xBE, p.vcomh);
    _contrast = p.contrast;
    writeCmdArg(0x81, _contrast);
  }
}

void HalOled::setDriveMode(const uint8_t mode) {
  const uint8_t idx = mode < DRIVE_MODE_COUNT ? mode : 0;
  _driveMode = idx;
  if (!_present || (_ctrlKind != CTRL_SH1122 && _ctrlKind != CTRL_SSD1362)) return;
  beginXfer();
  if (_displayOn) writeCmd(0xAE);
  applyDriveRegisters(_ctrlKind, idx);
  if (_displayOn) writeCmd(0xAF);
  endXfer();
}

void HalOled::deepSleep() {
  if (!_present) return;
  setPower(false);
  digitalWrite(_cs, HIGH);
}
