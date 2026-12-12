#include "video_view.h"

#include <QMetaObject>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <utility>

#include "video_node.h"

namespace ratcast::app {

VideoView::VideoView(QQuickItem* parent) : QQuickItem(parent), inbox_(std::make_shared<Inbox>()) {
    inbox_->view = this;
    setFlag(ItemHasContents);
}

VideoView::~VideoView() {
    std::lock_guard lock(inbox_->mutex);
    inbox_->view = nullptr;
    inbox_->picture.reset();
}

VideoView::Sink VideoView::sink() {
    return [inbox = inbox_](VideoFrame picture) {
        std::lock_guard lock(inbox->mutex);
        if (!inbox->view) return;
        inbox->picture = std::move(picture);
        inbox->fresh = true;
        if (std::exchange(inbox->update_posted, true)) return;
        // Under the lock: the view cannot go before the call is queued, and
        // a queued call to a view that has gone is dropped.
        QMetaObject::invokeMethod(inbox->view, &VideoView::picture_arrived, Qt::QueuedConnection);
    };
}

void VideoView::clear() {
    {
        std::lock_guard lock(inbox_->mutex);
        inbox_->picture.reset();
        inbox_->fresh = false;
        inbox_->cleared = true;
    }
    if (!picture_size_.isEmpty()) {
        picture_size_ = {};
        Q_EMIT pictureSizeChanged();
    }
    update();
}

bool VideoView::refreshPendingFrame() {
    auto* surface = window();
    if (!surface || !surface->isVisible() || !isVisible()) return false;
    {
        std::lock_guard lock(inbox_->mutex);
        if (!inbox_->fresh || !inbox_->picture) return false;
    }
    // The item may still be marked dirty from before the native child was hidden.
    // Wake the window as well. Only updatePaintNode consumes and counts the frame.
    update();
    surface->update();
    return true;
}

void VideoView::setUpscaleClarity(bool enabled) {
    if (upscale_clarity_ == enabled) return;
    upscale_clarity_ = enabled;
    Q_EMIT upscaleClarityChanged();
    update();
}

void VideoView::picture_arrived() {
    QSize size;
    {
        std::lock_guard lock(inbox_->mutex);
        inbox_->update_posted = false;
        if (inbox_->picture) {
            size = QSize(int(inbox_->picture->width()), int(inbox_->picture->height()));
        }
    }
    if (size != picture_size_) {
        picture_size_ = size;
        Q_EMIT pictureSizeChanged();
    }
    update();
}

QSGNode* VideoView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* node = static_cast<VideoNode*>(old);
    std::optional<VideoFrame> picture;
    bool cleared = false;
    bool fresh = false;
    {
        std::lock_guard lock(inbox_->mutex);
        if (inbox_->fresh || !node) picture = inbox_->picture;
        fresh = std::exchange(inbox_->fresh, false);
        cleared = std::exchange(inbox_->cleared, false);
    }
    if (picture) {
        submitted_capture_ms_ = std::chrono::duration_cast<std::chrono::milliseconds>(
            picture->capture_time().time_since_epoch()).count();
        if (!node) node = new VideoNode;
        node->set_picture(std::move(*picture),
                          window() && window()->rendererInterface()->graphicsApi() ==
                                          QSGRendererInterface::OpenGL);
        if (fresh) ++submitted_frames_;
    } else if (cleared) {
        submitted_capture_ms_ = 0;
        delete node;
        return nullptr;
    }
    if (node) {
        const QRectF target = placed(node->picture_size());
        const qreal scale = window() ? window()->effectiveDevicePixelRatio() : 1.0;
        node->setClarity(upscale_clarity_ && target.width() * scale > node->picture_size().width());
        node->place(target);
    }
    return node;
}

QRectF VideoView::placed(QSize picture) const {
    const QRectF fit = fitted(picture, boundingRect());
    if (fit.isEmpty() || !window()) return fit;
    // In the window's units, where its pixels lie; a transform (a mirror) and
    // the item's own position go there and back.
    return mapRectFromScene(snapped(mapRectToScene(fit), window()->effectiveDevicePixelRatio()));
}

void VideoView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    // Moved, the picture may be off the screen's pixels.
    if (now != before) update();
}

void VideoView::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged) update();
}

}  // namespace ratcast::app
