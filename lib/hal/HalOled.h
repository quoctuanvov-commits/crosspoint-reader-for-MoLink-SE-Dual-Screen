#pragma once

#include <cstddef>
#include <cstdint>

class Print;
class SPIClass;

class HalOled {
  static constexpr uint8_t CTRL_SSD1322 = 0;
  static constexpr uint8_t CTRL_SH1122 = 1;
  static constexpr uint8_t CTRL_SSD1362 = 2;

  bool _present = false;
  bool _displayOn = false;
  uint8_t _ctrlKind = CTRL_SSD1322;
  bool _useBitBang = false;
  bool _debugFreeze = false;
  uint8_t _spiMode = 0;  // SPI_MODE0 (0) or SPI_MODE3 (3)
  int8_t _sclk = -1;
  int8_t _mosi = -1;
  int8_t _cs = -1;
  int8_t _dc = -1;
  int8_t _rst = -1;
  uint16_t _width = 0;
  uint16_t _height = 0;
  uint32_t _spiHz = 4000000;
  uint8_t _contrast = 0xFF;
  uint8_t _masterContrast = 0x0F;
  uint8_t _driveMode = 0;
  uint32_t _presentCount = 0;
  uint32_t _lastNonZeroBytes = 0;
  SPIClass* _spi = nullptr;

  void beginXfer();
  void endXfer();
  void txByte(uint8_t b);
  void txBufBytes(const uint8_t* data, size_t len);
  void writeCmd(uint8_t cmd);
  void writeData(uint8_t data);
  void writeCmdData(uint8_t cmd, uint8_t d0);       // SSD1322: cmd DC=0, data DC=1
  void writeCmdData2(uint8_t cmd, uint8_t d0, uint8_t d1);
  void writeCmdArg(uint8_t cmd, uint8_t arg);        // SH1122/SSD1362: both cmd & arg DC=0
  void writeCmdArg2(uint8_t cmd, uint8_t a0, uint8_t a1);
  void initControllerRegisters(uint8_t ctrlKind, uint8_t mode, bool allOn, bool turnOn);
  void applyDriveRegisters(uint8_t ctrlKind, uint8_t mode);
  void setWindow(uint8_t colStart, uint8_t colEnd, uint8_t rowStart, uint8_t rowEnd);
  void clearGram();
  void flushDiagnosticBuffer(uint8_t ctrlKind);      // 0=SSD1322, 1=SH1122, 2=SSD1362

 public:
  static constexpr uint16_t OLED_W = 256;
  static constexpr uint16_t OLED_H = 64;
  static constexpr uint8_t DRIVE_MODE_COUNT = 4;

  bool begin();
  bool isPresent() const { return _present; }
  bool isDisplayOn() const { return _displayOn; }

  void setPower(bool on);
  void setDriveMode(uint8_t mode);
  uint8_t driveMode() const { return _driveMode; }
  void setContrast(uint8_t contrast, uint8_t masterContrast);

  // Convert 1bpp GfxRenderer strip planes (`0` bit = ink, `1` bit = cleared) into
  // SSD1322/SH1122/SSD1362 4bpp nibbles (`bright=0x0F`, `dim=0x08`, `off=0x00`) and push to GRAM
  // only when the rendered bytes differ from the previous frame.
  void presentMonoPlanes(const uint8_t* brightPlane, const uint8_t* dimPlane, uint16_t srcStrideBytes,
                         bool flipped180, bool forceFlush = false);

  void debugRunCommand(const char* args, Print& out);

  void deepSleep();
};

extern HalOled halOled;
