#include "mobile_encoder.h"

#include <QThread>
#include <QThreadPool>

#include <atomic>
#include <utility>

namespace {
std::atomic_int pendingReleases{0};
}

MobileEncoder::MobileEncoder(std::unique_ptr<ratcast::VideoEncoder> encoder)
    : encoder_(std::move(encoder)) {}

MobileEncoder::~MobileEncoder() {
    if (!QThread::isMainThread()) return;
    ++pendingReleases;
    QThreadPool::globalInstance()->start([encoder = std::move(encoder_)]() mutable {
        encoder.reset();
        --pendingReleases;
    });
}

bool MobileEncoder::stopping() { return pendingReleases.load() != 0; }
