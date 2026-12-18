#ifndef BMSUART_H
#define BMSUART_H

#include <Arduino.h>

#define BMS_UART_NUM 2
#define BMS_UART_RX_PIN 16
#define BMS_UART_TX_PIN 17
#define BMS_UART_BAUD 9600

#define BMS_UART_MAX_FRAME 578
#define BMS_UART_RX_BUFFER 128

class BMSUART {
 public:
  BMSUART(uint8_t uartNum, int8_t rxPin, int8_t txPin, uint32_t baud = BMS_UART_BAUD)
      : _serial(uartNum), _rxPin(rxPin), _txPin(txPin), _baud(baud) {}

  void begin();

  void send(const uint8_t* data, size_t len);

  bool readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs = 5);

  static uint16_t crc16(const uint8_t* buf, uint16_t len);

 private:
  HardwareSerial _serial;
  int8_t _rxPin;
  int8_t _txPin;
  uint32_t _baud;

  uint8_t _frame[BMS_UART_MAX_FRAME];
  uint16_t _frameLen = 0;
  unsigned long _lastByteMs = 0;
};

extern BMSUART bmsUart;

#endif  // BMSUART_H