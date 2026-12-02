#include "crc16.h"


std::uint16_t crc16Modbus(const std::uint8_t *data, int len)
{
    std::uint16_t crc = 0xFFFF;//初值 0xFFFF
    for(int i=0;i<len;i++){
        crc^=data[i];
        for(int bit =0;bit<8;bit++){
            if(crc&0x0001){
                crc>>=1;
                crc^=0xA001;//多项式 0x8005（反射后 0xA001）
                // crc^=0x8005;
            }
            else{
                crc>>=1;
            }
        }
    }
    return crc;
}
