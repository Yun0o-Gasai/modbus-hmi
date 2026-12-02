#include "modbus.h"
#include "crc16.h"

namespace {

// 所有取字节的地方都走这里：QByteArray::at() 返回 char，
// MSVC 下有符号，0x80 以上直接当 quint8 用会被符号扩展污染
quint8 byteAt(const QByteArray &b, int i)
{
    return static_cast<quint8>(b.at(i));
}

} // namespace

QByteArray buildReadHoldingFrame(quint8 slaveAddr, quint16 startAddr, quint16 regCount)
{
    QByteArray f;
    f.reserve(8);

    f.append(static_cast<char>(slaveAddr));   // ① 从站地址
    f.append(static_cast<char>(0x03));        // ② 功能码

    // ③ 数据字段：大端（高字节在前）
    f.append(static_cast<char>((startAddr >> 8) & 0xFF));
    f.append(static_cast<char>(startAddr & 0xFF));
    f.append(static_cast<char>((regCount >> 8) & 0xFF));
    f.append(static_cast<char>(regCount & 0xFF));

    // ④ CRC：小端（低字节在前）—— 全帧唯一的例外
    const quint16 crc = crc16Modbus(
        reinterpret_cast<const quint8 *>(f.constData()), static_cast<int>(f.size()));
    f.append(static_cast<char>(crc & 0xFF));
    f.append(static_cast<char>((crc >> 8) & 0xFF));

    return f;
}

QString exceptionText(quint8 code)
{
    switch (code) {
    case 0x01: return QStringLiteral("非法功能码：设备不支持该功能");
    case 0x02: return QStringLiteral("非法数据地址：寄存器地址越界");
    case 0x03: return QStringLiteral("非法数据值：写入的值超出范围");
    case 0x04: return QStringLiteral("从站设备故障");
    case 0x05: return QStringLiteral("确认：请求已接受，正在处理");
    case 0x06: return QStringLiteral("从站设备忙");
    case 0x08: return QStringLiteral("存储奇偶校验错");
    case 0x0A: return QStringLiteral("网关路径不可用");
    case 0x0B: return QStringLiteral("网关目标设备无响应");
    default:
        return QStringLiteral("未知异常码 0x%1")
            .arg(QString::number(code, 16).toUpper().rightJustified(2, QLatin1Char('0')));
    }
}

ModbusResult parseHoldingResponse(const QByteArray &frame, quint8 expectSlave)
{
    ModbusResult r;

    // ================= 关卡 ①：长度 =================
    if (frame.size() < 4) {
        r.error = QStringLiteral("帧太短，只有 %1 字节").arg(frame.size());
        return r;
    }

    // ================= 关卡 ②：CRC =================
    // 整帧重算必须为 0，
    // 比"单独比较两个 CRC 字节"更简洁，而且字节序写反立刻暴露。
    // 这一关必须排在解释任何字段之前：CRC 不过，后面读到的全是垃圾。
    const quint16 residue = crc16Modbus(
        reinterpret_cast<const quint8 *>(frame.constData()), static_cast<int>(frame.size()));
    if (residue != 0x0000) {
        r.error = QStringLiteral("CRC 校验失败（残差 0x%1）")
                      .arg(QString::number(residue, 16).toUpper().rightJustified(4, QLatin1Char('0')));
        return r;
    }

    // ================= 关卡 ③：从站地址 =================
    // RS485 是总线，一条线上可能挂多台设备，必须确认是"我问的那台"回的。
    // expectSlave 传 0 表示不校验（调试时方便）。
    r.slave = byteAt(frame, 0);
    if (expectSlave != 0 && r.slave != expectSlave) {
        r.error = QStringLiteral("从站地址不符：期望 %1，实际 %2")
                      .arg(expectSlave).arg(r.slave);
        return r;
    }

    // ================= 关卡 ④：功能码 / 异常响应 =================
    r.func = byteAt(frame, 1);

    if (r.func & 0x80) {                       // 最高位为 1 = 异常响应
        if (frame.size() != 5) {
            r.error = QStringLiteral("异常响应固定 5 字节，实际 %1").arg(frame.size());
            return r;
        }
        r.exceptionCode = byteAt(frame, 2);
        r.error = QStringLiteral("设备返回异常：%1").arg(exceptionText(r.exceptionCode));
        return r;                              // ok 保持 false
    }

    if (r.func != 0x03) {
        r.error = QStringLiteral("功能码不符：期望 0x03，实际 0x%1")
                      .arg(QString::number(r.func, 16).toUpper().rightJustified(2, QLatin1Char('0')));
        return r;
    }

    // ================= 关卡 ⑤：字节数自洽 =================
    if (frame.size() < 5) {
        r.error = QStringLiteral("0x03 响应至少 5 字节，实际 %1").arg(frame.size());
        return r;
    }

    const int byteCount = static_cast<int>(byteAt(frame, 2));
    if (byteCount == 0) {
        r.error = QStringLiteral("数据区长度为 0，03 响应至少应返回 2 字节");
        return r;   // ok 保持 false
    }
    if (byteCount % 2 != 0) {
        r.error = QStringLiteral("数据字节数为奇数（%1），寄存器 16 位必须成对").arg(byteCount);
        return r;
    }
    if (frame.size() != byteCount + 5) {
        r.error = QStringLiteral("字节数字段声称 %1，但实际数据区只有 %2")
                      .arg(byteCount).arg(frame.size() - 5);
        return r;
    }

    // ================= 全部通过，取数据 =================
    const int dataBegin = 3;
    const int dataEnd   = 3 + byteCount;
    r.values.reserve(byteCount / 2);
    for (int i = dataBegin; i + 1 < dataEnd; i += 2) {
        const quint16 hi = byteAt(frame, i);
        const quint16 lo = byteAt(frame, i + 1);
        r.values.append(static_cast<quint16>((hi << 8) | lo));   // 大端：高字节在前
    }

    r.ok = true;
    return r;
}

