// SPDX-License-Identifier: MIT
#include "firmware.h"

#include <QFileInfo>
#include <QtEndian>

#include <algorithm>
#include <cstring>

namespace swmcu::sim {

namespace {

constexpr uint32_t kUf2Magic0 = 0x0A324655u;
constexpr uint32_t kUf2Magic1 = 0x9E5D5157u;
constexpr uint32_t kUf2Magic2 = 0x0AB16F30u;

FirmwareImage fail(FirmwareImage image, const QString& key, const QString& detail = QString())
{
    image.valid = false;
    image.errorKey = key;
    image.errorDetail = detail;
    return image;
}

void normalizeSegments(FirmwareImage& image)
{
    if (image.segments.isEmpty())
        return;
    std::sort(image.segments.begin(), image.segments.end(),
              [](const FirmwareSegment& a, const FirmwareSegment& b) { return a.address < b.address; });

    QVector<FirmwareSegment> merged;
    for (const auto& seg : image.segments) {
        if (seg.data.isEmpty())
            continue;
        if (!merged.isEmpty()) {
            FirmwareSegment& last = merged.last();
            const uint64_t lastEnd = uint64_t(last.address) + uint64_t(last.data.size());
            if (uint64_t(seg.address) <= lastEnd) {
                const uint64_t newEnd = std::max(lastEnd, uint64_t(seg.address) + uint64_t(seg.data.size()));
                const qsizetype grow = qsizetype(newEnd - lastEnd);
                if (grow > 0)
                    last.data.append(QByteArray(grow, '\0'));
                const qsizetype offset = qsizetype(uint64_t(seg.address) - uint64_t(last.address));
                if (offset + seg.data.size() <= last.data.size()) {
                    std::memcpy(last.data.data() + offset, seg.data.constData(), size_t(seg.data.size()));
                }
                continue;
            }
        }
        merged.append(seg);
    }
    image.segments = merged;
}

bool validateRanges(FirmwareImage& image, const FlashLayout& layout)
{
    if (layout.size == 0)
        return true;
    const uint64_t lo = layout.base;
    const uint64_t hi = uint64_t(layout.base) + layout.size;
    for (const auto& seg : image.segments) {
        const uint64_t start = seg.address;
        const uint64_t end = start + uint64_t(seg.data.size());
        if (end > hi || start < lo) {
            image.valid = false;
            image.errorKey = QStringLiteral("firmware.error.out_of_range");
            image.errorDetail = QStringLiteral("0x%1-0x%2 outside 0x%3-0x%4")
                                    .arg(start, 0, 16)
                                    .arg(end, 0, 16)
                                    .arg(lo, 0, 16)
                                    .arg(hi, 0, 16);
            return false;
        }
    }
    return true;
}

int hexNibble(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

bool readHexByte(const char* p, uint8_t& out)
{
    const int hi = hexNibble(p[0]);
    const int lo = hexNibble(p[1]);
    if (hi < 0 || lo < 0)
        return false;
    out = uint8_t((hi << 4) | lo);
    return true;
}

} // namespace

QString firmwareFormatName(FirmwareFormat format)
{
    switch (format) {
    case FirmwareFormat::Binary:
        return QStringLiteral("BIN");
    case FirmwareFormat::IntelHex:
        return QStringLiteral("HEX");
    case FirmwareFormat::Elf:
        return QStringLiteral("ELF");
    case FirmwareFormat::Uf2:
        return QStringLiteral("UF2");
    }
    return QStringLiteral("BIN");
}

FirmwareFormat firmwareFormatFromName(const QString& name)
{
    const QString lower = name.toLower();
    if (lower == QLatin1String("hex") || lower == QLatin1String("ihex") || lower == QLatin1String("intelhex"))
        return FirmwareFormat::IntelHex;
    if (lower == QLatin1String("elf"))
        return FirmwareFormat::Elf;
    if (lower == QLatin1String("uf2"))
        return FirmwareFormat::Uf2;
    return FirmwareFormat::Binary;
}

uint32_t crc32Ieee(const QByteArray& data)
{
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (char ch : data)
        crc = table[(crc ^ uint8_t(ch)) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

uint32_t FirmwareImage::totalBytes() const
{
    uint32_t total = 0;
    for (const auto& s : segments)
        total += uint32_t(s.data.size());
    return total;
}

uint32_t FirmwareImage::startAddress() const
{
    if (segments.isEmpty())
        return 0;
    uint32_t start = UINT32_MAX;
    for (const auto& s : segments)
        start = std::min(start, s.address);
    return start;
}

uint32_t FirmwareImage::endAddress() const
{
    uint32_t end = 0;
    for (const auto& s : segments)
        end = std::max(end, uint32_t(s.address + uint32_t(s.data.size())));
    return end;
}

QByteArray FirmwareImage::flatBytes() const
{
    if (segments.isEmpty())
        return {};
    const uint32_t start = startAddress();
    const uint32_t end = endAddress();
    QByteArray out(qsizetype(end - start), '\0');
    for (const auto& s : segments) {
        const qsizetype offset = qsizetype(s.address - start);
        if (offset >= 0 && offset + s.data.size() <= out.size())
            std::memcpy(out.data() + offset, s.data.constData(), size_t(s.data.size()));
    }
    return out;
}

uint32_t FirmwareImage::crc32() const
{
    // Deterministic CRC over the start address followed by the flattened image.
    const QByteArray flat = flatBytes();
    const uint32_t startLe = qToLittleEndian(startAddress());
    const QByteArray startBytes = QByteArray::fromRawData(reinterpret_cast<const char*>(&startLe), 4);
    return crc32Ieee(startBytes + flat);
}

FirmwareImage parseIntelHex(const QByteArray& bytes, const FlashLayout& layout)
{
    FirmwareImage image;
    image.format = FirmwareFormat::IntelHex;
    image.valid = false;

    uint32_t upper = 0;
    bool sawEof = false;
    bool sawData = false;
    QVector<FirmwareSegment> segments;

    const QList<QByteArray> lines = bytes.split('\n');
    for (int lineNo = 0; lineNo < lines.size(); ++lineNo) {
        QByteArray line = lines.at(lineNo).trimmed();
        if (line.isEmpty())
            continue;
        if (!line.startsWith(':'))
            return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                        QStringLiteral("line %1").arg(lineNo + 1));
        // Strip optional trailing comments/CR.
        const int cr = line.indexOf('\r');
        if (cr >= 0)
            line.truncate(cr);
        const QByteArray hex = line.mid(1);
        if (hex.size() < 10 || (hex.size() % 2) != 0)
            return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                        QStringLiteral("line %1").arg(lineNo + 1));
        const int byteCount = hex.size() / 2;
        QByteArray raw(byteCount, '\0');
        for (int i = 0; i < byteCount; ++i) {
            uint8_t b = 0;
            if (!readHexByte(hex.constData() + i * 2, b))
                return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                            QStringLiteral("line %1").arg(lineNo + 1));
            raw[i] = char(b);
        }
        const uint8_t len = uint8_t(raw.at(0));
        if (byteCount != int(len) + 5)
            return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                        QStringLiteral("line %1").arg(lineNo + 1));
        uint8_t sum = 0;
        for (int i = 0; i < byteCount; ++i)
            sum = uint8_t(sum + uint8_t(raw.at(i)));
        if (sum != 0)
            return fail(image, QStringLiteral("firmware.error.hex_checksum"),
                        QStringLiteral("line %1").arg(lineNo + 1));

        const uint16_t addr16 = uint16_t((uint8_t(raw.at(1)) << 8) | uint8_t(raw.at(2)));
        const uint8_t type = uint8_t(raw.at(3));
        const QByteArray data = raw.mid(4, len);

        switch (type) {
        case 0x00: {
            if (len > 0) {
                FirmwareSegment seg;
                seg.address = upper + addr16;
                seg.data = data;
                segments.append(seg);
                sawData = true;
            }
            break;
        }
        case 0x01:
            sawEof = true;
            break;
        case 0x02: {
            if (len != 2)
                return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                            QStringLiteral("line %1").arg(lineNo + 1));
            upper = uint32_t((uint8_t(data.at(0)) << 8) | uint8_t(data.at(1))) << 4;
            break;
        }
        case 0x03: {
            if (len == 4) {
                const uint32_t cs = uint32_t((uint8_t(data.at(0)) << 8) | uint8_t(data.at(1)));
                const uint32_t ip = uint32_t((uint8_t(data.at(2)) << 8) | uint8_t(data.at(3)));
                image.entry = (cs << 4) + ip;
                image.hasEntry = true;
            }
            break;
        }
        case 0x04: {
            if (len != 2)
                return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                            QStringLiteral("line %1").arg(lineNo + 1));
            upper = uint32_t((uint8_t(data.at(0)) << 8) | uint8_t(data.at(1))) << 16;
            break;
        }
        case 0x05: {
            if (len == 4) {
                image.entry = (uint32_t(uint8_t(data.at(0))) << 24) | (uint32_t(uint8_t(data.at(1))) << 16)
                              | (uint32_t(uint8_t(data.at(2))) << 8) | uint32_t(uint8_t(data.at(3)));
                image.hasEntry = true;
            }
            break;
        }
        default:
            return fail(image, QStringLiteral("firmware.error.hex_syntax"),
                        QStringLiteral("record type %1 at line %2").arg(type).arg(lineNo + 1));
        }
        if (sawEof)
            break;
    }

    if (!sawData)
        return fail(image, QStringLiteral("firmware.error.empty"));
    image.segments = segments;
    normalizeSegments(image);
    if (!validateRanges(image, layout))
        return image;
    image.valid = true;
    return image;
}

FirmwareImage parseUf2(const QByteArray& bytes, const FlashLayout& layout)
{
    FirmwareImage image;
    image.format = FirmwareFormat::Uf2;
    image.valid = false;

    constexpr int kBlockSize = 512;
    if (bytes.size() < kBlockSize || (bytes.size() % kBlockSize) != 0)
        return fail(image, QStringLiteral("firmware.error.uf2_invalid"));

    const int blocks = bytes.size() / kBlockSize;
    QVector<FirmwareSegment> segments;
    int dataBlocks = 0;
    for (int i = 0; i < blocks; ++i) {
        const QByteArray block = bytes.mid(i * kBlockSize, kBlockSize);
        const auto* p = reinterpret_cast<const uint8_t*>(block.constData());
        const uint32_t m0 = qFromLittleEndian<uint32_t>(p + 0);
        const uint32_t m1 = qFromLittleEndian<uint32_t>(p + 4);
        const uint32_t m2 = qFromLittleEndian<uint32_t>(p + 508);
        if (m0 != kUf2Magic0 || m1 != kUf2Magic1 || m2 != kUf2Magic2)
            return fail(image, QStringLiteral("firmware.error.uf2_invalid"),
                        QStringLiteral("block %1").arg(i));
        const uint32_t flags = qFromLittleEndian<uint32_t>(p + 8);
        const uint32_t targetAddr = qFromLittleEndian<uint32_t>(p + 12);
        const uint32_t payloadSize = qFromLittleEndian<uint32_t>(p + 16);
        if (payloadSize > 476)
            return fail(image, QStringLiteral("firmware.error.uf2_invalid"),
                        QStringLiteral("block %1 payload").arg(i));
        if (flags & 0x00000001u) // not main flash
            continue;
        FirmwareSegment seg;
        seg.address = targetAddr;
        seg.data = block.mid(32, int(payloadSize));
        if (!seg.data.isEmpty()) {
            segments.append(seg);
            ++dataBlocks;
        }
    }
    if (dataBlocks == 0)
        return fail(image, QStringLiteral("firmware.error.empty"));
    image.segments = segments;
    normalizeSegments(image);
    if (!validateRanges(image, layout))
        return image;
    image.valid = true;
    return image;
}

FirmwareImage parseElf(const QByteArray& bytes, const FlashLayout& layout)
{
    FirmwareImage image;
    image.format = FirmwareFormat::Elf;
    image.valid = false;
    if (bytes.size() < 52)
        return fail(image, QStringLiteral("firmware.error.elf_invalid"));
    const auto* p = reinterpret_cast<const uint8_t*>(bytes.constData());
    if (p[0] != 0x7F || p[1] != 'E' || p[2] != 'L' || p[3] != 'F')
        return fail(image, QStringLiteral("firmware.error.elf_invalid"));
    if (p[4] != 1) // ELFCLASS32
        return fail(image, QStringLiteral("firmware.error.elf_unsupported"),
                    QStringLiteral("ELF class %1").arg(int(p[4])));
    if (p[5] != 1) // little endian
        return fail(image, QStringLiteral("firmware.error.elf_unsupported"),
                    QStringLiteral("big-endian ELF"));
    const uint16_t machine = qFromLittleEndian<uint16_t>(p + 18);
    const uint32_t entry = qFromLittleEndian<uint32_t>(p + 24);
    const uint32_t phoff = qFromLittleEndian<uint32_t>(p + 28);
    const uint16_t phentsize = qFromLittleEndian<uint16_t>(p + 42);
    const uint16_t phnum = qFromLittleEndian<uint16_t>(p + 44);

    Q_UNUSED(machine);
    if (phnum == 0 || phentsize < 32)
        return fail(image, QStringLiteral("firmware.error.elf_no_segments"));
    if (uint64_t(phoff) + uint64_t(phnum) * phentsize > uint64_t(bytes.size()))
        return fail(image, QStringLiteral("firmware.error.elf_invalid"));

    QVector<FirmwareSegment> segments;
    for (uint16_t i = 0; i < phnum; ++i) {
        const uint8_t* ph = p + phoff + uint32_t(i) * phentsize;
        const uint32_t type = qFromLittleEndian<uint32_t>(ph + 0);
        const uint32_t offset = qFromLittleEndian<uint32_t>(ph + 4);
        const uint32_t vaddr = qFromLittleEndian<uint32_t>(ph + 8);
        const uint32_t paddr = qFromLittleEndian<uint32_t>(ph + 12);
        const uint32_t filesz = qFromLittleEndian<uint32_t>(ph + 16);
        const uint32_t memsz = qFromLittleEndian<uint32_t>(ph + 20);
        Q_UNUSED(memsz);
        if (type != 1) // PT_LOAD
            continue;
        if (filesz == 0)
            continue;
        if (uint64_t(offset) + filesz > uint64_t(bytes.size()))
            return fail(image, QStringLiteral("firmware.error.elf_invalid"),
                        QStringLiteral("segment %1").arg(i));
        FirmwareSegment seg;
        seg.address = paddr != 0 ? paddr : vaddr;
        seg.data = bytes.mid(int(offset), int(filesz));
        segments.append(seg);
    }
    if (segments.isEmpty())
        return fail(image, QStringLiteral("firmware.error.elf_no_segments"));
    image.segments = segments;
    image.entry = entry;
    image.hasEntry = true;
    // An ELF may contain loadable sections outside flash (e.g. RAM-initialised
    // data). Keep only segments that fall inside flash; reject when none remain.
    QVector<FirmwareSegment> kept;
    const uint64_t lo = layout.base;
    const uint64_t hi = uint64_t(layout.base) + layout.size;
    for (const auto& s : segments) {
        const uint64_t a = s.address;
        const uint64_t e = a + uint64_t(s.data.size());
        if (a >= lo && e <= hi)
            kept.append(s);
    }
    if (kept.isEmpty())
        return fail(image, QStringLiteral("firmware.error.out_of_range"),
                    QStringLiteral("no loadable segment inside flash"));
    image.segments = kept;
    normalizeSegments(image);
    if (!validateRanges(image, layout))
        return image;
    image.valid = true;
    return image;
}

FirmwareImage parseFirmware(const QByteArray& bytes, const QString& fileName, const FlashLayout& layout,
                            uint32_t defaultLoadAddress, const QString& forcedFormat)
{
    FirmwareImage image;
    image.fileName = fileName;
    if (bytes.isEmpty())
        return fail(image, QStringLiteral("firmware.error.empty"));

    const QString suffix = QFileInfo(fileName).suffix().toLower();
    QString formatName = forcedFormat.toLower();
    if (formatName.isEmpty()) {
        if (suffix == QLatin1String("hex") || suffix == QLatin1String("ihex"))
            formatName = QStringLiteral("hex");
        else if (suffix == QLatin1String("elf"))
            formatName = QStringLiteral("elf");
        else if (suffix == QLatin1String("uf2"))
            formatName = QStringLiteral("uf2");
        else if (suffix == QLatin1String("bin") || suffix == QLatin1String("raw"))
            formatName = QStringLiteral("bin");
        else if (bytes.startsWith("\x7f""ELF"))
            formatName = QStringLiteral("elf");
        else if (bytes.size() >= 8 && qFromLittleEndian<uint32_t>(reinterpret_cast<const uint8_t*>(bytes.constData())) == kUf2Magic0)
            formatName = QStringLiteral("uf2");
        else if (bytes.trimmed().startsWith(':'))
            formatName = QStringLiteral("hex");
        else
            formatName = QStringLiteral("bin");
    }

    if (formatName == QLatin1String("hex"))
        return parseIntelHex(bytes, layout);
    if (formatName == QLatin1String("elf"))
        return parseElf(bytes, layout);
    if (formatName == QLatin1String("uf2"))
        return parseUf2(bytes, layout);

    // Raw binary
    image.format = FirmwareFormat::Binary;
    const uint32_t loadAddr = defaultLoadAddress != 0 ? defaultLoadAddress : layout.base;
    const uint64_t end = uint64_t(loadAddr) + uint64_t(bytes.size());
    if (layout.size != 0 && (loadAddr < layout.base || end > uint64_t(layout.base) + layout.size)) {
        return fail(image, QStringLiteral("firmware.error.out_of_range"),
                    QStringLiteral("0x%1-0x%2 outside 0x%3-0x%4")
                        .arg(loadAddr, 0, 16)
                        .arg(end, 0, 16)
                        .arg(layout.base, 0, 16)
                        .arg(uint64_t(layout.base) + layout.size, 0, 16));
    }
    FirmwareSegment seg;
    seg.address = loadAddr;
    seg.data = bytes;
    image.segments.append(seg);
    image.valid = true;
    return image;
}

} // namespace swmcu::sim
