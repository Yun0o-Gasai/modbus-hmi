#include "framparser.h"
#include "crc16.h"

    namespace {
    constexpr int kNeedMoreData = -1;   // 数据不足，长度还算不出来
    constexpr int kBadStart     = -2;   // 开头不像 Modbus 帧，需丢掉 1 字节重找
    constexpr int kMaxByteCount = 250;  // 03 响应数据区上限：125 个寄存器 × 2
    constexpr int kExceptionLen = 5;    // 异常响应固定长度：地址+功能码+异常码+CRC2
}

QVector<QByteArray> FramParser::feed(const QByteArray &chunk)
{
    m_buffer.append(chunk);

    QVector <QByteArray> frames;

    while(true){
        const int need = expectedLenth();

        if (need == kNeedMoreData)
            break;                            // 半包：等下一次 readyRead

        if (need == kBadStart) {
            m_buffer.remove(0, 1);            // 挪一格，重新找帧头
            continue;
        }
        if (m_buffer.size() < need)
            break;                             // 长度已知但字节没到齐 → 半包

        const QByteArray candidate = m_buffer.left(need);
        const quint16 residue = crc16Modbus(
            reinterpret_cast<const quint8 *>(candidate.constData()),
            static_cast<int>(candidate.size()));
        if(residue==0x0000){
            frames.append(candidate);
            m_buffer.remove(0, need);         // 这一帧消费掉
        }
        else{
                //CRC 不过，多半是"切的位置错了"，不是整帧全坏。
                // 只丢 1 字节重新对齐——丢整帧可能把好帧一起扔了。
            m_buffer.remove(0, 1);
        }
    }
    return frames;

}

int FramParser::expectedLenth() const
{
                                                                 //"地址+功能码"不全
    if(m_buffer.size()<2){
        return kNeedMoreData;
    }

    const quint8 func = static_cast<quint8>(m_buffer.at(1));
    // 先看功能码最高位，决定用哪套长度规则。
    // 异常响应没有"字节数"字段，frame[2] 是异常码！地址+功能码+异常码+CRC2
    // 顺序反了就会把异常码当长度，去等一个永远等不到的帧。
    if(func & 0x80){
        return kExceptionLen;
    }

    if (func != 0x03){

        return kBadStart;
    }                                                           // 不认识的功能码，算不出长度
    if (m_buffer.size() < 3){
        return kNeedMoreData;
    }                                                           // 还差"字节数"字段
    const int byteCount = static_cast<quint8>(m_buffer.at(2));

    if (byteCount == 0 || byteCount > kMaxByteCount || (byteCount % 2) != 0){
        return kBadStart;
    }                                                           // 长度不可能 → 当前位置不是帧头

    return 3 + byteCount + 2;                                   // 地址1 + 功能码1 + 字节数1 + 数据N + CRC2
}
