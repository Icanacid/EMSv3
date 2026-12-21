#include "uart.h"

Stm32Uart stm32Uart(STM32_UART_NUM, STM32_UART_RX_PIN, STM32_UART_TX_PIN);

void Stm32Uart::begin() {
  _serial.setRxBufferSize(STM32_UART_RX_BUFFER);  // harus sebelum begin()
  _serial.begin(_baud, SERIAL_8N1, _rxPin, _txPin);
  _frameLen = 0;
}

void Stm32Uart::send(const uint8_t* data, size_t len) {
  while (_serial.available()) _serial.read();  // buang balasan lama
  _frameLen = 0;                               // buang frame setengah jadi

  _serial.write(data, len);
  _serial.flush();  // tunggu sampai benar-benar terkirim
}

bool Stm32Uart::readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs) {
  while (_serial.available()) {
    const uint8_t b = _serial.read();

    if (_frameLen >= STM32_UART_MAX_FRAME) {  // overflow: buang frame ini
      _frameLen = 0;
      return false;
    }
    _frame[_frameLen++] = b;
    _lastByteMs = millis();
  }

  if (_frameLen == 0) return false;                   // belum ada data
  if (millis() - _lastByteMs <= gapMs) return false;  // frame masih berjalan

  // Jeda cukup -> frame selesai
  const bool valid = _frameLen >= 5;  // minimal 5 byte
  if (valid) {
    memcpy(outBuf, _frame, _frameLen);
    outLen = _frameLen;
  }
  _frameLen = 0;
  return valid;
}

uint16_t Stm32Uart::crc16(const uint8_t* buf, uint16_t len) {
  uint16_t crc = 0xFFFF;

  for (uint16_t pos = 0; pos < len; pos++) {
    crc ^= (uint16_t)buf[pos];

    for (int i = 8; i != 0; i--) {
      if (crc & 0x0001) {
        crc >>= 1;
        crc ^= 0xA001;
      } else {
        crc >>= 1;
      }
    }
  }
  return crc;
}