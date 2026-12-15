// SPDX-License-Identifier: MIT
#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

namespace swmcu::sim {

enum class FirmwareFormat {
    Binary,
    IntelHex,
    Elf,
    Uf2,
};

struct FirmwareSegment {
    uint32_t address = 0;
    QByteArray data;
};

struct FirmwareImage {
    bool valid = false;
    QString errorKey;
    QString errorDetail;
    FirmwareFormat format = FirmwareFormat::Binary;
    QVector<FirmwareSegment> segments;
    bool hasEntry = false;
    uint32_t entry = 0;
    QString fileName;

    uint32_t crc32() const;
    uint32_t totalBytes() const;
    uint32_t startAddress() const;
    uint32_t endAddress() const;
    QByteArray flatBytes() const;
};

struct FlashLayout {
    uint32_t base = 0;
    uint32_t size = 0;
};

QString firmwareFormatName(FirmwareFormat format);
FirmwareFormat firmwareFormatFromName(const QString& name);

// Parse firmware bytes. The default load address is used for raw binaries and
// when it is zero the layout base is used. All addresses must land inside the
// target's flash layout, otherwise the image is rejected with a translated
// error key in errorKey and technical detail in errorDetail.
FirmwareImage parseFirmware(const QByteArray& bytes, const QString& fileName, const FlashLayout& layout,
                            uint32_t defaultLoadAddress = 0, const QString& forcedFormat = QString());

// Low-level helpers exposed for unit tests.
FirmwareImage parseIntelHex(const QByteArray& bytes, const FlashLayout& layout);
FirmwareImage parseElf(const QByteArray& bytes, const FlashLayout& layout);
FirmwareImage parseUf2(const QByteArray& bytes, const FlashLayout& layout);
uint32_t crc32Ieee(const QByteArray& data);

} // namespace swmcu::sim
