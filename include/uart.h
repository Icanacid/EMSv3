#ifndef UART_H
#define UART_H

#include <Arduino.h>

#define STM32_UART_NUM 2
#define STM32_UART_RX_PIN 16
#define STM32_UART_TX_PIN 17
#define STM32_UART_BAUD 9600

#define STM32_UART_MAX_FRAME 578
#define STM32_UART_RX_BUFFER 1024

class Stm32Uart {
 public:
  Stm32Uart(uint8_t uartNum, int8_t rxPin, int8_t txPin, uint32_t baud = STM32_UART_BAUD)
      : _serial(uartNum), _rxPin(rxPin), _txPin(txPin), _baud(baud) {}

  void begin();  // panggil sekali di setup()

  // Kirim request (buang sisa RX dulu, lalu tunggu sampai selesai terkirim).
  void send(const uint8_t* data, size_t len);

  // Terima satu frame (non-blocking; selesai setelah jeda gapMs tanpa byte baru).
  // Dipanggil berulang dari loop(). Return true bila ada frame utuh >= 5 byte.
  bool readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs = 5);

  static uint16_t crc16(const uint8_t* buf, uint16_t len);

 private:
  HardwareSerial _serial;
  int8_t _rxPin;
  int8_t _txPin;
  uint32_t _baud;

  uint8_t _frame[STM32_UART_MAX_FRAME];
  uint16_t _frameLen = 0;
  unsigned long _lastByteMs = 0;
};

extern Stm32Uart stm32Uart;

#endif