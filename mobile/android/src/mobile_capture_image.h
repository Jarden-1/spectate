#pragma once

#include "ratcast/engine/video_frame.h"

#include <QImage>

QImage mobileCaptureImage(const ratcast::VideoFrame& frame, int longestSide = 0);
