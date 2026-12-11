#pragma once

#include "ratcast/engine/video_source.h"

#include <QImage>
#include <QObject>
#include <QRectF>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <memory>

class MobileCardCapture final : public QObject {
    Q_OBJECT

public:
    explicit MobileCardCapture(QObject* parent = nullptr);
    ~MobileCardCapture() override;

    using Source = std::unique_ptr<ratcast::VideoSource>;
    std::function<Source(Source)> sourceTap() const;
    void request(int kind, const QRectF& anchor, const QRectF& crop);
    void recognized(qint64 request, const QString& name, const QString& details, int health);
    void clear();

Q_SIGNALS:
    void cardUpdated(const QVariantMap& card);
    void status(const QString& message);

private:
    class Frames;
    void check();
    void cropFinished(qint64 request, QImage sample);
    void checkFinished(qint64 request, const QImage& sample);

    std::shared_ptr<Frames> frames_;
    QThreadPool worker_;
    QTimer validation_;
    QTimer deadline_;
    qint64 request_ = 0;
    int kind_ = 0;
    QRectF anchor_;
    QRectF crop_;
    QImage reference_;
    QVariantMap card_;
    bool busy_ = false;
    bool checking_ = false;
    bool sent_ = false;
};
