#pragma once

#include "call_controller.h"

#include <mutex>
#include <utility>

namespace ratcast::app {

/// Where pictures go: whichever view is set, from a player's or a source's
/// thread.
struct CallController::Pictures {
    std::mutex mutex;
    VideoView::Sink sink;
    VideoView::Sink mirror;

    void set(VideoView::Sink to) {
        std::lock_guard lock(mutex);
        sink = std::move(to);
    }
    void set_mirror(VideoView::Sink to) {
        std::lock_guard lock(mutex);
        mirror = std::move(to);
    }
    void operator()(VideoFrame picture) {
        std::lock_guard lock(mutex);
        if (mirror) mirror(picture);
        if (sink) sink(std::move(picture));
    }
};

}  // namespace ratcast::app
