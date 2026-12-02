#ifndef CRC16_H
#define CRC16_H

#include <cstdint>

// Modbus RTU 用 CRC-16：多项式 0x8005（反射后 0xA001），初值 0xFFFF，结果不取反
std::uint16_t crc16Modbus(const std::uint8_t *data, int len);

#endif // CRC16_H
