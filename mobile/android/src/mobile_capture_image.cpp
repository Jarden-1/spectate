#include "mobile_capture_image.h"

#include "ratcast/engine/video_convert.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
QImage readYuv(const ratcast::VideoFrame& frame, QSize target) {
    const bool interleaved = frame.format() == ratcast::PixelFormat::NV12;
    const auto luma = frame.plane(0);
    const auto blue = frame.plane(1);
    const auto red = interleaved ? blue : frame.plane(2);
    if (!luma.data || !blue.data || !red.data) return {};

    const auto matrix = ratcast::rgb_from_yuv(frame.color_space());
    std::array<std::array<int, 4>, 3> coefficients{};
    for (int channel = 0; channel < 3; ++channel) {
        for (int i = 0; i < 3; ++i)
            coefficients[channel][i] = int(std::lround(matrix[channel][i] * 256));
        coefficients[channel][3] = int(std::lround(matrix[channel][3] * 255 * 256));
    }
    const auto component = [](const auto& row, int y, int u, int v) {
        return std::clamp((row[0] * y + row[1] * u + row[2] * v + row[3] + 128) / 256, 0, 255);
    };

    std::vector<int> columns(size_t(target.width()));
    const auto sourceAt = [](int index, int source, int targetSize) {
        return int((qint64(2 * index + 1) * source) / (2 * targetSize));
    };
    for (int x = 0; x < target.width(); ++x) columns[x] = sourceAt(x, int(frame.width()), target.width());

    QImage result(target, QImage::Format_RGBA8888);
    if (result.isNull()) return {};
    for (int y = 0; y < target.height(); ++y) {
        const int sourceY = sourceAt(y, int(frame.height()), target.height());
        const auto* ys = luma.data + sourceY * luma.stride;
        const auto* us = blue.data + (sourceY / 2) * blue.stride;
        const auto* vs = red.data + (sourceY / 2) * red.stride;
        auto* pixels = result.scanLine(y);
        for (int sourceX : columns) {
            const int chromaX = sourceX / 2;
            const int v = interleaved ? vs[2 * chromaX + 1] : vs[chromaX];
            const int u = interleaved ? us[2 * chromaX] : us[chromaX];
            const int l = ys[sourceX];
            *pixels++ = uchar(component(coefficients[0], l, u, v));
            *pixels++ = uchar(component(coefficients[1], l, u, v));
            *pixels++ = uchar(component(coefficients[2], l, u, v));
            *pixels++ = 255;
        }
    }
    return result;
}
}  // namespace

QImage mobileCaptureImage(const ratcast::VideoFrame& frame, int longestSide) {
    if (frame.empty()) return {};
    const auto downloaded = ratcast::download_frame(frame);
    if (!downloaded) return {};
    const auto& picture = *downloaded;
    const QSize size(int(picture.width()), int(picture.height()));
    const QSize target = longestSide > 0 && std::max(size.width(), size.height()) > longestSide
        ? size.scaled(longestSide, longestSide, Qt::KeepAspectRatio) : size;
    if (target.width() <= 0 || target.height() <= 0) return {};
    if (picture.format() == ratcast::PixelFormat::NV12 || picture.format() == ratcast::PixelFormat::I420)
        return readYuv(picture, target);

    const auto format = picture.format() == ratcast::PixelFormat::RGBA ? QImage::Format_RGBA8888
        : picture.format() == ratcast::PixelFormat::BGRA ? QImage::Format_ARGB32 : QImage::Format_Invalid;
    if (format == QImage::Format_Invalid) return {};
    const QImage view(picture.plane(0).data, size.width(), size.height(),
                      qsizetype(picture.plane(0).stride), format);
    return target == size ? view.copy() : view.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
