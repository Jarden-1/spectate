#pragma once

#include "ratcast/engine/video_source.h"

#include <QImage>
#include <QObject>
#include <QRectF>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <memory>
#include <vector>

class MobileCardCapture final : public QObject {
    Q_OBJECT

public:
    explicit MobileCardCapture(QObject* parent = nullptr);
    ~MobileCardCapture() override;

    using Source = std::unique_ptr<ratcast::VideoSource>;
    std::function<Source(Source)> sourceTap() const;
    void setHostUiVisible(bool visible);
    bool captureStopping() const;
    void request(int kind, const QRectF& anchor, const QRectF& crop);
    void recognized(qint64 request, const QString& name, const QString& details, int health);
    void clear();

Q_SIGNALS:
    void cardsUpdated(const QVariantList& cards, double frame);
    void status(const QString& message);

private:
    class Frames;
    struct Entry {
        QVariantMap card;
        QRectF target;
        QRectF referenceRect;
        QImage reference;
        QSize pictureSize;
        qint64 until = 0;
    };

    void check();
    void cropFinished(qint64 request, QRectF rect, QImage sample, QSize pictureSize);
    void checkFinished(qint64 request, std::vector<Entry> remaining);

    std::shared_ptr<Frames> frames_;
    QThreadPool worker_;
    QTimer validation_;
    QTimer deadline_;
    qint64 request_ = 0;
    int kind_ = 0;
    Entry draft_;
    std::vector<Entry> entries_;
    bool busy_ = false;
    bool checking_ = false;
    bool sent_ = false;
};
