// SPDX-License-Identifier: MIT
// Unit tests for Intel HEX, raw binary, ELF32 and UF2 firmware handling.

#include "sim/firmware.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QtEndian>

#include <cstdio>
#include <cstring>

using namespace swmcu::sim;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const QString& label, const QString& detail = QString())
{
    ++g_checks;
    if (condition) {
        std::printf("  ok   %s\n", qPrintable(label));
    } else {
        ++g_failures;
        std::printf("  FAIL %s%s%s\n", qPrintable(label), detail.isEmpty() ? "" : " — ", qPrintable(detail));
    }
}

QByteArray hexRecord(uint16_t address, uint8_t type, const QByteArray& data)
{
    QByteArray rec;
    rec.append(':');
    rec.append(QByteArray::number(data.size(), 16).rightJustified(2, '0').toUpper());
    rec.append(QByteArray::number(address, 16).rightJustified(4, '0').toUpper());
    rec.append(QByteArray::number(type, 16).rightJustified(2, '0').toUpper());
    for (char c : data)
        rec.append(QByteArray::number(uchar(c), 16).rightJustified(2, '0').toUpper());
    uint8_t sum = uint8_t(data.size()) + uint8_t(address & 0xFF) + uint8_t(address >> 8) + type;
    for (char c : data)
        sum = uint8_t(sum + uint8_t(c));
    sum = uint8_t(~sum + 1);
    rec.append(QByteArray::number(sum, 16).rightJustified(2, '0').toUpper());
    rec.append('\n');
    return rec;
}

QByteArray makeHex()
{
    QByteArray out;
    out += hexRecord(0x0000, 0x04, QByteArray::fromHex("0800")); // upper = 0x0800_0000
    out += hexRecord(0x0000, 0x00, QByteArray::fromHex("11223344"));
    out += hexRecord(0x0004, 0x00, QByteArray::fromHex("5566"));
    out += hexRecord(0x0000, 0x05, QByteArray::fromHex("08000045"));
    out += hexRecord(0x0000, 0x01, QByteArray());
    out += '\n';
    return out;
}

QByteArray makeElf(const QVector<QPair<uint32_t, QByteArray>>& segments, uint32_t entry, bool elf64 = false,
                   bool bigEndian = false, bool truncate = false)
{
    const uint32_t ehSize = 52;
    const uint32_t phSize = 32;
    QByteArray out;
    out.resize(int(ehSize + phSize * segments.size()));
    out.fill('\0');
    auto* p = reinterpret_cast<uint8_t*>(out.data());
    p[0] = 0x7F;
    p[1] = 'E';
    p[2] = 'L';
    p[3] = 'F';
    p[4] = elf64 ? 2 : 1;
    p[5] = bigEndian ? 2 : 1;
    p[6] = 1;
    qToLittleEndian<uint16_t>(2, p + 16);  // ET_EXEC
    qToLittleEndian<uint16_t>(40, p + 18); // EM_ARM
    qToLittleEndian<uint32_t>(1, p + 20);
    qToLittleEndian<uint32_t>(entry, p + 24);
    qToLittleEndian<uint32_t>(ehSize, p + 28);
    qToLittleEndian<uint16_t>(ehSize, p + 40);
    qToLittleEndian<uint16_t>(phSize, p + 42);
    qToLittleEndian<uint16_t>(uint16_t(segments.size()), p + 44);

    for (int i = 0; i < segments.size(); ++i) {
        const uint32_t dataOff = uint32_t(out.size());
        uint8_t* ph = p + ehSize + i * phSize;
        qToLittleEndian<uint32_t>(1, ph + 0); // PT_LOAD
        qToLittleEndian<uint32_t>(dataOff, ph + 4);
        qToLittleEndian<uint32_t>(segments.at(i).first, ph + 8);
        qToLittleEndian<uint32_t>(segments.at(i).first, ph + 12);
        qToLittleEndian<uint32_t>(uint32_t(segments.at(i).second.size()), ph + 16);
        qToLittleEndian<uint32_t>(uint32_t(segments.at(i).second.size()), ph + 20);
        qToLittleEndian<uint32_t>(5, ph + 24); // PF_R | PF_X
        qToLittleEndian<uint32_t>(0x1000, ph + 28);
        out += segments.at(i).second;
    }
    if (truncate)
        out.truncate(32);
    return out;
}

QByteArray makeUf2(const QVector<QPair<uint32_t, QByteArray>>& blocks, bool badMagic = false, uint32_t payloadOverride = 0)
{
    QByteArray out;
    for (int i = 0; i < blocks.size(); ++i) {
        QByteArray blk(512, '\0');
        auto* p = reinterpret_cast<uint8_t*>(blk.data());
        qToLittleEndian<uint32_t>(0x0A324655u, p + 0);
        qToLittleEndian<uint32_t>(0x9E5D5157u, p + 4);
        qToLittleEndian<uint32_t>(badMagic ? 0xDEADBEEFu : 0x0AB16F30u, p + 508);
        qToLittleEndian<uint32_t>(0, p + 8); // flags
        qToLittleEndian<uint32_t>(blocks.at(i).first, p + 12);
        const uint32_t payload = payloadOverride ? payloadOverride : uint32_t(blocks.at(i).second.size());
        qToLittleEndian<uint32_t>(payload, p + 16);
        qToLittleEndian<uint32_t>(uint32_t(i), p + 20);
        qToLittleEndian<uint32_t>(uint32_t(blocks.size()), p + 24);
        qToLittleEndian<uint32_t>(0xE48BFF56u, p + 28);
        if (blocks.at(i).second.size() <= 476)
            std::memcpy(p + 32, blocks.at(i).second.constData(), size_t(blocks.at(i).second.size()));
        out += blk;
    }
    return out;
}

} // namespace

int main()
{
    std::printf("swmcu firmware parser checks\n");

    // CRC32 reference vector.
    check(crc32Ieee("123456789") == 0xCBF43926u, "CRC32 IEEE reference vector",
          QStringLiteral("0x%1").arg(crc32Ieee("123456789"), 8, 16, QLatin1Char('0')));

    // ---- Raw binary -------------------------------------------------------
    {
        const FlashLayout layout{0x10000000, 1024};
        const QByteArray data = QByteArray::fromHex("0102030405060708");
        FirmwareImage img = parseFirmware(data, QStringLiteral("app.bin"), layout);
        check(img.valid, "BIN parses");
        check(img.format == FirmwareFormat::Binary, "BIN format detected");
        check(img.segments.size() == 1 && img.segments.first().address == 0x10000000u, "BIN loads at flash base");
        check(img.totalBytes() == 8, "BIN total size");
        check(img.startAddress() == 0x10000000u && img.endAddress() == 0x10000008u, "BIN range");

        img = parseFirmware(data, QStringLiteral("app.bin"), layout, 0x10000010u);
        check(img.valid && img.startAddress() == 0x10000010u, "BIN honours explicit load address");

        img = parseFirmware(QByteArray(2048, 'x'), QStringLiteral("too-big.bin"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.out_of_range"), "BIN outside flash rejected");

        img = parseFirmware(QByteArray(), QStringLiteral("empty.bin"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.empty"), "empty image rejected");

        QByteArray withPrefix = QByteArray::fromHex("7f454c46");
        img = parseFirmware(withPrefix, QStringLiteral("mystery.dat"), layout);
        check(!img.valid && img.format == FirmwareFormat::Elf
                  && img.errorKey == QLatin1String("firmware.error.elf_invalid"),
              "ELF magic sniffing");
    }

    // ---- Intel HEX --------------------------------------------------------
    {
        const FlashLayout layout{0x08000000, 65536};
        const QByteArray hex = makeHex();
        FirmwareImage img = parseFirmware(hex, QStringLiteral("app.hex"), layout);
        check(img.valid, "HEX parses", img.errorKey + QStringLiteral(" ") + img.errorDetail);
        check(img.format == FirmwareFormat::IntelHex, "HEX format detected");
        check(img.segments.size() == 1, "HEX contiguous records merged");
        check(img.totalBytes() == 6, "HEX total bytes");
        check(img.startAddress() == 0x08000000u, "HEX base address");
        check(img.flatBytes() == QByteArray::fromHex("112233445566"), "HEX payload bytes");
        check(img.hasEntry && img.entry == 0x08000045u, "HEX start linear address");

        QByteArray bad = hex;
        bad[9] = (bad[9] == '0') ? '1' : '0';
        img = parseFirmware(bad, QStringLiteral("bad.hex"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.hex_checksum"), "HEX checksum error");

        img = parseFirmware(QByteArray("not a hex file\n"), QStringLiteral("bad.hex"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.hex_syntax"), "HEX syntax error");

        QByteArray outOfRange = hexRecord(0x0000, 0x04, QByteArray::fromHex("2000"));
        outOfRange += hexRecord(0x0000, 0x00, QByteArray::fromHex("AABB"));
        outOfRange += hexRecord(0x0000, 0x01, QByteArray());
        img = parseFirmware(outOfRange, QStringLiteral("range.hex"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.out_of_range"), "HEX range validation");

        QFile demo(QStringLiteral("firmware/demos/stm32-blinky/firmware.hex"));
        check(demo.open(QIODevice::ReadOnly), "STM32 demo hex readable");
        if (demo.isOpen()) {
            img = parseFirmware(demo.readAll(), QStringLiteral("firmware.hex"), layout);
            check(img.valid && img.startAddress() == 0x08000000u, "STM32 demo hex parses");
            check(img.totalBytes() == 1296, "STM32 demo size 1296 bytes", QString::number(img.totalBytes()));
            check(img.crc32() == 0x50676697u, "STM32 demo CRC32 stable",
                  QStringLiteral("0x%1").arg(img.crc32(), 8, 16, QLatin1Char('0')));
        }
    }

    // ---- ELF32 ------------------------------------------------------------
    {
        const FlashLayout layout{0x08000000, 65536};
        QVector<QPair<uint32_t, QByteArray>> segs;
        segs.append({0x08000000u, QByteArray::fromHex("0010002001000000")});
        segs.append({0x20000000u, QByteArray::fromHex("AABBCCDD")}); // RAM segment, ignored
        const QByteArray elf = makeElf(segs, 0x08000009u);
        FirmwareImage img = parseFirmware(elf, QStringLiteral("app.elf"), layout);
        check(img.valid, "ELF32 parses", img.errorKey + QStringLiteral(" ") + img.errorDetail);
        check(img.format == FirmwareFormat::Elf, "ELF format detected");
        check(img.segments.size() == 1, "ELF keeps flash segment only");
        check(img.flatBytes() == QByteArray::fromHex("0010002001000000"), "ELF flash payload");
        check(img.hasEntry && img.entry == 0x08000009u, "ELF entry point");

        img = parseFirmware(makeElf(segs, 0x08000009u, true), QStringLiteral("app64.elf"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.elf_unsupported"), "ELF64 rejected cleanly");

        img = parseFirmware(makeElf(segs, 0x08000009u, false, true), QStringLiteral("app-be.elf"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.elf_unsupported"), "big-endian ELF rejected");

        QVector<QPair<uint32_t, QByteArray>> ramOnly;
        ramOnly.append({0x20000000u, QByteArray::fromHex("AABB")});
        img = parseFirmware(makeElf(ramOnly, 0x20000001u), QStringLiteral("ram.elf"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.out_of_range"), "ELF without flash segments rejected");

        img = parseFirmware(makeElf(segs, 0x08000009u, false, false, true).left(40), QStringLiteral("trunc.elf"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.elf_invalid"), "truncated ELF rejected");

        img = parseFirmware(QByteArray("garbage"), QStringLiteral("app.elf"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.elf_invalid"), "garbage .elf rejected");
    }

    // ---- UF2 --------------------------------------------------------------
    {
        const FlashLayout layout{0x10000000, 2 * 1024 * 1024};
        QVector<QPair<uint32_t, QByteArray>> blocks;
        blocks.append({0x10000000u, QByteArray::fromHex("0010002001000000")});
        blocks.append({0x10000008u, QByteArray::fromHex("09000000AABBCCDD")});
        const QByteArray uf2 = makeUf2(blocks);
        FirmwareImage img = parseFirmware(uf2, QStringLiteral("app.uf2"), layout);
        check(img.valid, "UF2 parses", img.errorKey + QStringLiteral(" ") + img.errorDetail);
        check(img.format == FirmwareFormat::Uf2, "UF2 format detected");
        check(img.totalBytes() == 16, "UF2 payload size");
        check(img.flatBytes() == QByteArray::fromHex("001000200100000009000000AABBCCDD"), "UF2 merged payload");
        check(img.startAddress() == 0x10000000u, "UF2 target address");

        img = parseFirmware(makeUf2(blocks, true), QStringLiteral("bad.uf2"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.uf2_invalid"), "UF2 bad magic rejected");

        img = parseFirmware(makeUf2(blocks, false, 500), QStringLiteral("bad.uf2"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.uf2_invalid"), "UF2 oversized payload rejected");

        QVector<QPair<uint32_t, QByteArray>> outOfRange;
        outOfRange.append({0x30000000u, QByteArray::fromHex("00")});
        img = parseFirmware(makeUf2(outOfRange), QStringLiteral("range.uf2"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.out_of_range"), "UF2 range validation");

        img = parseFirmware(makeUf2(blocks).left(100), QStringLiteral("short.uf2"), layout);
        check(!img.valid && img.errorKey == QLatin1String("firmware.error.uf2_invalid"), "partial UF2 rejected");
    }

    // ---- Format helpers ---------------------------------------------------
    check(firmwareFormatName(FirmwareFormat::IntelHex) == QLatin1String("HEX"), "format name HEX");
    check(firmwareFormatName(FirmwareFormat::Uf2) == QLatin1String("UF2"), "format name UF2");
    check(firmwareFormatFromName(QStringLiteral("elf")) == FirmwareFormat::Elf, "format lookup elf");
    check(firmwareFormatFromName(QStringLiteral("bin")) == FirmwareFormat::Binary, "format lookup bin");

    std::printf("\n%s: %d of %d checks passed\n", g_failures == 0 ? "PASS" : "FAIL", g_checks - g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
