// SPDX-License-Identifier: MIT
#include "firmwarecontroller.h"

#include "i18n.h"
#include "model/catalog.h"
#include "sim/firmware.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

using namespace swmcu::model;
using namespace swmcu::sim;

namespace swmcu::app {

namespace {

constexpr int kMaxFirmwareBytes = 16 * 1024 * 1024;

QString describeImageError(const FirmwareImage& image)
{
    QString message = i18n::translateKey(image.errorKey.isEmpty() ? "firmware.error.invalid" : image.errorKey.toUtf8().constData());
    if (!image.errorDetail.isEmpty())
        message += QStringLiteral(" (%1)").arg(image.errorDetail);
    return message;
}

} // namespace

FirmwareController::FirmwareController(QObject* parent)
    : QObject(parent)
{
    loadBuiltinManifest();
    m_flashTimer.setSingleShot(true);
    connect(&m_flashTimer, &QTimer::timeout, this, &FirmwareController::finishProgress);
}

void FirmwareController::loadBuiltinManifest()
{
    QFile file(QStringLiteral(":/firmware/manifest.json"));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonArray arr = doc.object().value(QStringLiteral("firmwares")).toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        Item item;
        item.id = o.value(QStringLiteral("id")).toString();
        item.nameKey = o.value(QStringLiteral("nameKey")).toString();
        item.descKey = o.value(QStringLiteral("descKey")).toString();
        item.boardId = o.value(QStringLiteral("board")).toString();
        item.projectId = o.value(QStringLiteral("project")).toString();
        item.source = QStringLiteral("builtin");
        QString fileRel = o.value(QStringLiteral("file")).toString();
        item.resourcePath = QStringLiteral(":/firmware/%1").arg(fileRel);
        const QString fmt = o.value(QStringLiteral("format")).toString();
        item.format = fmt.isEmpty() ? QFileInfo(fileRel).suffix().toUpper() : fmt.toUpper();
        const BoardDef* board = Catalog::instance().board(item.boardId);
        if (!board)
            continue;
        item.name = QFileInfo(fileRel).fileName();
        QFile f(item.resourcePath);
        if (f.open(QIODevice::ReadOnly)) {
            item.bytes = f.readAll();
            const FlashLayout layout{board->flashBase, board->flashSize};
            const FirmwareImage image = parseFirmware(item.bytes, item.name, layout, 0, item.format);
            item.valid = image.valid;
            item.size = uint32_t(item.bytes.size());
            item.crc = image.valid ? image.crc32() : crc32Ieee(item.bytes);
            item.hasEntry = image.hasEntry;
            item.entry = image.entry;
            item.loadAddress = image.valid ? image.startAddress() : board->flashBase;
        }
        m_items.append(item);
    }
}

QVariantMap FirmwareController::itemToVariant(const Item& item) const
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), item.id);
    m.insert(QStringLiteral("name"), item.name);
    m.insert(QStringLiteral("nameKey"), item.nameKey);
    m.insert(QStringLiteral("descKey"), item.descKey);
    m.insert(QStringLiteral("boardId"), item.boardId);
    m.insert(QStringLiteral("projectId"), item.projectId);
    m.insert(QStringLiteral("source"), item.source);
    m.insert(QStringLiteral("format"), item.format);
    m.insert(QStringLiteral("size"), item.size);
    m.insert(QStringLiteral("crc32"), item.crc);
    m.insert(QStringLiteral("crcHex"), QStringLiteral("0x%1").arg(item.crc, 8, 16, QLatin1Char('0')).toUpper().replace(QStringLiteral("0X"), QStringLiteral("0x")));
    m.insert(QStringLiteral("valid"), item.valid);
    m.insert(QStringLiteral("hasEntry"), item.hasEntry);
    m.insert(QStringLiteral("entry"), item.entry);
    m.insert(QStringLiteral("loadAddress"), item.loadAddress);
    const BoardDef* board = Catalog::instance().board(item.boardId);
    m.insert(QStringLiteral("arch"), board ? board->arch : QString());
    return m;
}

const FirmwareController::Item* FirmwareController::findItem(const QString& id) const
{
    for (const Item& item : m_items) {
        if (item.id == id)
            return &item;
    }
    return nullptr;
}

FirmwareController::Item* FirmwareController::findItemMutable(const QString& id)
{
    for (Item& item : m_items) {
        if (item.id == id)
            return &item;
    }
    return nullptr;
}

QVariantList FirmwareController::items() const
{
    QVariantList list;
    for (const Item& item : m_items)
        list.append(itemToVariant(item));
    return list;
}

QVariantMap FirmwareController::activeItem() const
{
    if (const Item* item = findItem(m_activeId))
        return itemToVariant(*item);
    return {};
}

void FirmwareController::setTargetBoard(const QString& boardId)
{
    if (m_targetBoard == boardId)
        return;
    m_targetBoard = boardId;
    emit targetBoardChanged();
}

QString FirmwareController::validateAndDecode(const Item& item, const QString& boardId, FirmwareImage* out,
                                              uint32_t loadAddressOverride) const
{
    const BoardDef* board = Catalog::instance().board(boardId);
    if (!board)
        return i18n::translateKey("firmware.error.unknown_board");
    QByteArray bytes = item.bytes;
    if (bytes.isEmpty() && !item.resourcePath.isEmpty()) {
        QFile f(item.resourcePath);
        if (!f.open(QIODevice::ReadOnly))
            return i18n::translateKey("firmware.error.file_missing");
        bytes = f.readAll();
    }
    if (bytes.isEmpty())
        return i18n::translateKey("firmware.error.empty");
    const FlashLayout layout{board->flashBase, board->flashSize};
    const uint32_t loadAddr = loadAddressOverride != 0 ? loadAddressOverride : item.loadAddress;
    const QString name = item.name.isEmpty() ? QStringLiteral("firmware.hex") : item.name;
    const FirmwareImage image = parseFirmware(bytes, name, layout, loadAddr, item.format);
    if (!image.valid)
        return describeImageError(image);
    if (out)
        *out = image;
    return {};
}

QVariantMap FirmwareController::embeddedRef(const Item& item) const
{
    QVariantMap ref;
    ref.insert(QStringLiteral("name"), item.name);
    ref.insert(QStringLiteral("format"), item.format.toLower());
    ref.insert(QStringLiteral("data"), QString::fromLatin1(item.bytes.toBase64()));
    ref.insert(QStringLiteral("loadAddress"), item.loadAddress);
    ref.insert(QStringLiteral("hasEntry"), item.hasEntry);
    ref.insert(QStringLiteral("entry"), item.entry);
    return ref;
}

bool FirmwareController::adoptProjectFirmware(const QVariantMap& ref, const QString& boardId,
                                              FirmwareImage* outImage, QString* error)
{
    if (error)
        error->clear();
    if (outImage)
        *outImage = FirmwareImage();
    setTargetBoard(boardId);

    // Drop a previous embedded firmware entry; imported items remain available.
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (m_items.at(i).source == QLatin1String("embedded"))
            m_items.removeAt(i);
    }

    if (ref.isEmpty()) {
        const bool hadActive = !m_activeId.isEmpty();
        m_activeId.clear();
        if (hadActive)
            emit activeChanged();
        emit itemsChanged();
        return true;
    }

    if (ref.contains(QStringLiteral("builtin"))) {
        const QString id = ref.value(QStringLiteral("builtin")).toString();
        const Item* item = findItem(id);
        if (!item || item->source != QLatin1String("builtin")) {
            if (error)
                *error = i18n::translateKey("firmware.error.file_missing");
            return false;
        }
        if (item->boardId != boardId) {
            if (error)
                *error = i18n::translateKey("firmware.error.board_mismatch");
            return false;
        }
        FirmwareImage image;
        const QString err = validateAndDecode(*item, boardId, &image);
        if (!err.isEmpty()) {
            if (error)
                *error = err;
            return false;
        }
        m_activeId = id;
        emit activeChanged();
        if (outImage)
            *outImage = image;
        return true;
    }

    if (ref.contains(QStringLiteral("data"))) {
        const BoardDef* board = Catalog::instance().board(boardId);
        if (!board) {
            if (error)
                *error = i18n::translateKey("firmware.error.unknown_board");
            return false;
        }
        Item item;
        item.id = QStringLiteral("project-embedded");
        item.name = ref.value(QStringLiteral("name")).toString();
        if (item.name.isEmpty())
            item.name = QStringLiteral("project.hex");
        item.source = QStringLiteral("embedded");
        item.boardId = boardId;
        item.format = ref.value(QStringLiteral("format")).toString();
        if (item.format.isEmpty())
            item.format = QStringLiteral("hex");
        item.format = item.format.toUpper();
        item.bytes = QByteArray::fromBase64(ref.value(QStringLiteral("data")).toString().toLatin1());
        item.loadAddress = ref.value(QStringLiteral("loadAddress")).toUInt();
        if (item.loadAddress == 0)
            item.loadAddress = board->flashBase;
        item.size = uint32_t(item.bytes.size());
        item.crc = crc32Ieee(item.bytes);
        FirmwareImage image;
        const QString err = validateAndDecode(item, boardId, &image);
        if (!err.isEmpty()) {
            if (error)
                *error = err;
            emit itemsChanged();
            return false;
        }
        item.valid = true;
        item.hasEntry = image.hasEntry;
        item.entry = image.entry;
        item.size = image.totalBytes();
        item.crc = image.crc32();
        m_items.append(item);
        m_activeId = item.id;
        emit itemsChanged();
        emit activeChanged();
        if (outImage)
            *outImage = image;
        return true;
    }

    if (error)
        *error = i18n::translateKey("firmware.error.invalid_ref");
    return false;
}

QString FirmwareController::importFirmware(const QUrl& url, const QString& boardId, const QString& format,
                                           int loadAddress)
{
    QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    if (path.startsWith(QStringLiteral("file:")))
        path = QUrl(path).toLocalFile();
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
        return i18n::translateKey("firmware.error.read_failed");
    if (info.size() > kMaxFirmwareBytes)
        return i18n::translateKey("firmware.error.too_large");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return i18n::translateKey("firmware.error.read_failed");
    const QByteArray bytes = f.readAll();
    if (bytes.isEmpty())
        return i18n::translateKey("firmware.error.empty");

    const BoardDef* board = Catalog::instance().board(boardId);
    if (!board)
        return i18n::translateKey("firmware.error.unknown_board");
    const FlashLayout layout{board->flashBase, board->flashSize};
    const QString name = info.fileName();
    const FirmwareImage image = parseFirmware(bytes, name, layout, uint32_t(loadAddress), format);
    if (!image.valid)
        return describeImageError(image);

    int n = 1;
    while (findItem(QStringLiteral("imported-%1").arg(n)))
        ++n;
    Item item;
    item.id = QStringLiteral("imported-%1").arg(n);
    item.name = name;
    item.boardId = boardId;
    item.source = QStringLiteral("imported");
    item.format = firmwareFormatName(image.format);
    item.bytes = bytes;
    item.loadAddress = image.startAddress();
    item.size = image.totalBytes();
    item.crc = image.crc32();
    item.hasEntry = image.hasEntry;
    item.entry = image.entry;
    item.valid = true;
    m_items.append(item);
    m_activeId = item.id;
    m_lastError.clear();
    setFlashState(QStringLiteral("idle"), 0.0);
    emit itemsChanged();
    emit activeChanged();
    return {};
}

void FirmwareController::selectFirmware(const QString& id)
{
    if (m_activeId == id)
        return;
    if (!findItem(id)) {
        emit errorOccurred(i18n::translateKey("firmware.error.file_missing"));
        return;
    }
    m_activeId = id;
    emit activeChanged();
}

void FirmwareController::removeFirmware(const QString& id)
{
    const Item* item = findItem(id);
    if (!item || item->source != QLatin1String("imported"))
        return;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == id) {
            m_items.removeAt(i);
            break;
        }
    }
    const bool wasActive = (m_activeId == id);
    if (wasActive)
        m_activeId.clear();
    emit itemsChanged();
    if (wasActive)
        emit activeChanged();
}

void FirmwareController::setFlashState(const QString& state, double progress, const QString& error)
{
    m_flashState = state;
    m_flashProgress = progress;
    if (!error.isEmpty() || state != QLatin1String("error"))
        m_lastError = error;
    m_busy = (state == QLatin1String("erasing") || state == QLatin1String("writing")
              || state == QLatin1String("verifying"));
    emit flashStateChanged();
}

void FirmwareController::clearFlashState()
{
    if (m_busy)
        return;
    m_lastError.clear();
    setFlashState(QStringLiteral("idle"), 0.0);
}

void FirmwareController::flashSelected()
{
    if (m_busy)
        return;
    const Item* item = findItem(m_activeId);
    if (!item) {
        const QString msg = i18n::translateKey("firmware.error.no_selection");
        m_lastError = msg;
        setFlashState(QStringLiteral("error"), 0.0, msg);
        emit errorOccurred(msg);
        return;
    }

    QString boardId = m_targetBoard;
    if (item->source == QLatin1String("builtin")) {
        boardId = item->boardId;
        if (boardId.isEmpty())
            boardId = m_targetBoard;
    } else if (boardId.isEmpty()) {
        boardId = item->boardId;
    }

    FirmwareImage image;
    const QString err = validateAndDecode(*item, boardId, &image);
    if (!err.isEmpty()) {
        m_lastError = err;
        setFlashState(QStringLiteral("error"), 0.0, err);
        emit errorOccurred(err);
        return;
    }

    QVariantMap ref;
    if (item->source == QLatin1String("builtin"))
        ref.insert(QStringLiteral("builtin"), item->id);
    else
        ref = embeddedRef(*item);

    m_pendingImage = image;
    m_pendingRef = ref;
    m_pendingBoard = boardId;
    m_flashStep = 0;
    m_lastError.clear();
    m_busy = true;
    m_flashState = QStringLiteral("erasing");
    m_flashProgress = 0.08;
    emit flashStarted();
    emit flashStateChanged();
    m_flashTimer.start(150);
}

void FirmwareController::finishProgress()
{
    static const struct Step {
        const char* state;
        double progress;
        int delayMs;
    } steps[] = {
        {"erasing", 0.16, 160},
        {"writing", 0.42, 200},
        {"writing", 0.70, 240},
        {"verifying", 0.90, 180},
        {"done", 1.0, 0},
    };
    constexpr int stepCount = int(sizeof(steps) / sizeof(steps[0]));
    if (m_flashStep >= stepCount) {
        m_busy = false;
        setFlashState(QStringLiteral("done"), 1.0);
        return;
    }
    const Step& step = steps[m_flashStep++];
    if (QLatin1String(step.state) == QLatin1String("done")) {
        m_busy = false;
        emit flashCompleted(m_pendingImage, m_pendingRef, m_pendingBoard);
        setFlashState(QStringLiteral("done"), 1.0);
        return;
    }
    m_flashState = QString::fromLatin1(step.state);
    m_flashProgress = step.progress;
    emit flashStateChanged();
    m_flashTimer.start(step.delayMs);
}

QString FirmwareController::formatHint() const
{
    return QStringLiteral("HEX · BIN · ELF · UF2");
}

} // namespace swmcu::app
