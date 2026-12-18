#ifndef RS485_H
#define RS485_H

#include <Arduino.h>

// ============================================
// GPIO RS485 per channel
// ============================================
#define RS485_RE_DE_PIN 21
#define RS485_RX_PIN 19
#define RS485_TX_PIN 18

// Ukuran buffer frame terbesar (≈ jumlah_cell × 6 + 200 byte).
// outBuf yang diberikan ke readFrame() minimal sebesar ini.
#define RS485_MAX_FRAME 578

// Satu class untuk satu channel RS485 (half-duplex, pin DE/RE digabung).
// Buat satu objek per channel; semua state (buffer, UART, pin) milik objeknya sendiri.
class RS485 {
 public:
  RS485(uint8_t uartNum, uint8_t dePin, int8_t rxPin, int8_t txPin, uint32_t baud = 9600)
      : _serial(uartNum), _dePin(dePin), _rxPin(rxPin), _txPin(txPin), _baud(baud) {}

  void begin();  // panggil sekali di setup()

  // Kirim data (otomatis buang sisa RX, atur DE/RE, tunggu selesai terkirim)
  void send(const uint8_t* data, size_t len);

  void send(const String& text) { send((const uint8_t*)text.c_str(), text.length()); }

  // Terima satu baris teks (diakhiri '\n'). Blocking maksimal timeoutMs.
  bool readLine(String& out, uint32_t timeoutMs = 50);

  // Terima satu frame Modbus RTU (non-blocking; frame dianggap selesai setelah jeda gapMs tanpa byte baru).
  // Dipanggil berulang dari loop(). Return true bila ada frame utuh >= 5 byte.
  bool readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs = 5);

  void flushRx();  // buang semua byte di buffer RX

  HardwareSerial& serial() { return _serial; }  // akses langsung: available(), read(), readBytes()

  static uint16_t crc16(const uint8_t* buf, uint16_t len);  // CRC Modbus

 private:
  HardwareSerial _serial;
  uint8_t _dePin;
  int8_t _rxPin;
  int8_t _txPin;
  uint32_t _baud;

  String _line;  // buffer readLine()

  uint8_t _frame[RS485_MAX_FRAME];  // buffer readFrame()
  uint16_t _frameLen = 0;
  unsigned long _lastByteMs = 0;
};

// Dua channel:
extern RS485 rs485Inverter;  // inverter  (UART1, pin *2)  - sama dengan port lama _RS485Serial2

#endif