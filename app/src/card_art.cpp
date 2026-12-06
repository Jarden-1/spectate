#include "card_art.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QRegularExpression>
#include <QUrl>

#include <cstring>
#include <memory>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

namespace {
constexpr const char* icon_keys[] = {"ammo", "burn", "charge", "coins", "stat-coins", "cooldown", "crit", "damage", "flying", "freeze",
    "haste", "heal", "health", "multicast", "poison", "rage", "regen", "reload", "shield", "slow", "xp"};
constexpr const char* hero_keys[] = {"Dooley", "Jules", "Karnok", "Mak", "Pygmalien", "Stelle", "TheDragons", "Vanessa"};

QImage read_webp(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 512 * 1024) return {};
    const auto bytes = file.readAll();
    const auto* codec = avcodec_find_decoder(AV_CODEC_ID_WEBP);
    if (!codec || bytes.isEmpty()) return {};

    auto free_context = [](AVCodecContext* context) { avcodec_free_context(&context); };
    auto free_packet = [](AVPacket* packet) { av_packet_free(&packet); };
    auto free_frame = [](AVFrame* frame) { av_frame_free(&frame); };
    std::unique_ptr<AVCodecContext, decltype(free_context)> context(avcodec_alloc_context3(codec));
    std::unique_ptr<AVPacket, decltype(free_packet)> packet(av_packet_alloc());
    std::unique_ptr<AVFrame, decltype(free_frame)> frame(av_frame_alloc());
    if (!context || !packet || !frame || av_new_packet(packet.get(), int(bytes.size())) < 0) return {};
    std::memcpy(packet->data, bytes.constData(), bytes.size());
    context->thread_count = 1;
    context->max_pixels = 1024 * 1024;
    if (avcodec_open2(context.get(), codec, nullptr) < 0 ||
        avcodec_send_packet(context.get(), packet.get()) < 0 ||
        avcodec_receive_frame(context.get(), frame.get()) < 0) return {};

    QImage result(frame->width, frame->height, QImage::Format_RGBA8888);
    if (result.isNull()) return {};
    std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scaler(
        sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format),
                       frame->width, frame->height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr),
        &sws_freeContext);
    if (!scaler) return {};
    uint8_t* output[4] = {result.bits(), nullptr, nullptr, nullptr};
    const int strides[4] = {int(result.bytesPerLine()), 0, 0, 0};
    if (sws_scale(scaler.get(), frame->data, frame->linesize, 0, frame->height, output, strides) != frame->height)
        return {};
    return result;
}

class CardArtProvider final : public QQuickImageProvider {
public:
    explicit CardArtProvider(QHash<QString, QImage> images)
        : QQuickImageProvider(Image), images_(std::move(images)) {}

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override
    {
        const QImage image = images_.value(id);
        if (size) *size = image.size();
        return requested.isValid() && !image.isNull()
            ? image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image;
    }

private:
    const QHash<QString, QImage> images_;
};
}

QVariantMap register_local_card_art(QQmlEngine& engine, const QString& directory)
{
    const QDir cache(directory);
    QFile index(cache.filePath(QStringLiteral("index.json")));
    if (!index.open(QIODevice::ReadOnly) || index.size() > 4 * 1024 * 1024) return {};
    const auto catalog = QJsonDocument::fromJson(index.readAll()).object();
    const QRegularExpression filename(QStringLiteral("\\A[a-f0-9]{20,64}\\.webp\\z"));
    QHash<QString, QImage> images;
    QVariantMap urls;
    auto add = [&](const QString& id, const QJsonValue& entry) {
        const QString name = entry.toString();
        if (!filename.match(name).hasMatch()) return;
        const QFileInfo file(cache.filePath(name));
        if (file.isSymLink() || !file.isFile()) return;
        QImage image = read_webp(file.filePath());
        if (image.isNull()) return;
        images.insert(id, std::move(image));
        urls.insert(id, QStringLiteral("image://card-art/") + id);
    };

    const auto icons = catalog.value(QStringLiteral("icons")).toObject();
    for (const auto* key : icon_keys)
        add(QString::fromLatin1(key), icons.value(QLatin1StringView(key)));

    const auto heroes = catalog.value(QStringLiteral("heroes")).toObject();
    for (const auto* key : hero_keys)
        add(QStringLiteral("hero/") + QString::fromLatin1(key).toLower(),
            heroes.value(QLatin1StringView(key)).toObject().value(QStringLiteral("emblem")));

    if (!images.isEmpty()) engine.addImageProvider(QStringLiteral("card-art"), new CardArtProvider(std::move(images)));
    return urls;
}

QVariantMap native_card_art(const QString& directory)
{
    const QDir folder(directory);
    QVariantMap urls;
    auto add = [&](const QString& id, const QString& key) {
        const QFileInfo file(folder.filePath(key + QStringLiteral(".png")));
        if (file.isFile() && !file.isSymLink())
            urls.insert(id, QUrl::fromLocalFile(file.absoluteFilePath()).toString(QUrl::FullyEncoded));
    };
    for (const auto* key : icon_keys) add(QString::fromLatin1(key), QString::fromLatin1(key));
    add(QStringLiteral("clock-face"), QStringLiteral("clock-face"));
    for (const auto* piece : {"health-fill", "health-end", "health-gloss", "encounter-mask",
                              "reward-coins", "reward-xp", "reward-loot", "reward-slot",
                              "reward-level", "reward-slot-xp", "reward-slot-loot",
                              "encounter-carpet", "encounter-xp-pip"})
        add(QString::fromLatin1(piece), QString::fromLatin1(piece));
    for (int tier = 0; tier < 5; ++tier) {
        const auto key = QStringLiteral("clock-") + QString::number(tier);
        add(key, key);
        const auto experience = QStringLiteral("encounter-xp-bar-") + QString::number(tier + 1);
        add(experience, experience);
        for (const auto* part : {"encounter-frame-", "skill-frame-", "reward-title-", "reward-panel-",
                                 "reward-level-frame-"}) {
            const auto decoration = QLatin1StringView(part) + QString::number(tier);
            add(decoration, decoration);
        }
        for (int span = 1; span <= 3; ++span) {
            const auto frame = QStringLiteral("item-frame-%1-%2").arg(span).arg(tier);
            add(frame, frame);
        }
    }
    for (const auto* key : hero_keys) {
        const auto hero = QString::fromLatin1(key).toLower();
        add(QStringLiteral("hero/") + hero, QStringLiteral("hero-") + hero);
    }
    const QRegularExpression portrait(QStringLiteral("\\Acard-([0-9a-f]{32})(-bg)?\\.png\\z"));
    for (const auto& file : folder.entryList({QStringLiteral("card-*.png")}, QDir::Files | QDir::NoSymLinks)) {
        const auto match = portrait.match(file);
        if (match.hasMatch()) add(QStringLiteral("card/") + match.captured(1) +
                                  (match.capturedLength(2) ? QStringLiteral("/background") : QString()), file.chopped(4));
    }
    return urls;
}
