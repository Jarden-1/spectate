#pragma once

#include "ratcast/engine/video_source.h"

#include <QElapsedTimer>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>

#include <memory>

class MobileCardRecognizer;

class MobileCardCapture final : public QObject {
    Q_OBJECT

public:
    explicit MobileCardCapture(QObject* parent = nullptr);
    ~MobileCardCapture() override;

    using Source = std::unique_ptr<ratcast::VideoSource>;
    std::function<Source(Source)> sourceTap() const;
    void setHostUiVisible(bool visible);
    void setSharing(bool sharing);
    void warmAutomatic();
    QString automaticReport() const;
    bool captureStopping() const;
    void clear();

Q_SIGNALS:
    void cardsUpdated(const QVariantList& cards, double frame);

private:
    class Frames;
    void scanAutomatically();
    void automaticFinished(qint64 generation, double frame, QVariantList cards, qint64 elapsed);
    void publishAutomatic(double frame);

    std::shared_ptr<Frames> frames_;
    QThreadPool automaticWorker_;
    std::unique_ptr<MobileCardRecognizer> recognizer_;
    QTimer automaticTimer_;
    QElapsedTimer lastAutomaticPost_;
    QVariantList automaticCards_;
    ratcast::Timestamp lastScan_;
    double automaticFrame_ = 0;
    qsizetype automaticCount_ = 0;
    qint64 failedReads_ = 0;
    qint64 automaticScanMs_ = -1;
    bool automaticDirty_ = false;
    qint64 automaticGeneration_ = 0;
    bool automaticPending_ = false;
    bool warmRequested_ = false;
    bool automaticPublished_ = false;
    bool sharing_ = false;
    bool hostUiVisible_ = true;
};
