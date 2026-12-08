#include "call_controller.h"

#include <QVariantMap>

#include <algorithm>
#include <cstdio>

#include "librats/util/logger.h"

namespace ratcast::app {
namespace {

/// A report's sections as QML reads them.
QVariantList to_variant(const std::vector<ReportSection>& sections) {
    QVariantList list;
    for (const ReportSection& section : sections) {
        QVariantList rows;
        for (const auto& [label, value] : section.rows) {
            rows.push_back(QVariantMap{{QStringLiteral("label"), QString::fromStdString(label)},
                                       {QStringLiteral("value"), QString::fromStdString(value)}});
        }
        list.push_back(QVariantMap{
            {QStringLiteral("title"), QString::fromStdString(section.title)},
            {QStringLiteral("quality"), QString::fromLatin1(to_string(section.verdict.quality))},
            {QStringLiteral("reason"), QString::fromStdString(section.verdict.reason)},
            {QStringLiteral("rows"), rows},
        });
    }
    return list;
}

}  // namespace

// ── How it goes ─────────────────────────────────────────────────────────────

void CallController::setStatsEvery(int seconds) {
    seconds = std::max(seconds, 0);
    if (seconds == stats_every_) return;
    stats_every_ = seconds;
    Q_EMIT statsEveryChanged();
    if (!call_) return;
    printer_.reset();
    printing_.stop();
    if (seconds == 0) return;
    printer_ = std::make_unique<CallMonitor>(*call_);
    printing_.start(seconds * 1000);
}

void CallController::start_monitoring() {
    monitor_ = std::make_unique<CallMonitor>(*call_);
    reporting_.start();
    printed_seconds_ = 0;
    logger_ = std::make_unique<CallMonitor>(*call_);
    logging_.start();
    if (stats_every_ > 0) {
        printer_ = std::make_unique<CallMonitor>(*call_);
        printing_.start(stats_every_ * 1000);
    }
}

void CallController::stop_monitoring() {
    if (monitor_) log_quality(quality_log_.finish());
    reporting_.stop();
    printing_.stop();
    logging_.stop();
    monitor_.reset();
    printer_.reset();
    logger_.reset();
    spectate_quality_hint_ = {};
    quality_watched_peer_.reset();
    if (stats_.isEmpty() && quality_.isEmpty()) return;
    stats_.clear();
    quality_.clear();
    quality_reason_.clear();
    Q_EMIT statsChanged();
}

void CallController::update_stats() {
    if (!monitor_) return;
    const CallReport report = monitor_->report();
    log_quality(quality_log_.update(report));
    stats_ = to_variant(report_sections(report));
    quality_ = QString::fromLatin1(to_string(report.verdict.quality));
    quality_reason_ = QString::fromStdString(report.verdict.reason);
    check_spectate_quality(report);
    Q_EMIT statsChanged();
}

void CallController::setSpectateShareFrameRate(int frame_rate) {
    frame_rate = frame_rate == 30 ? 30 : 60;
    if (spectate_share_frame_rate_ == frame_rate) return;
    spectate_share_frame_rate_ = frame_rate;
    Q_EMIT spectateShareFrameRateChanged();
}

void CallController::check_spectate_quality(const CallReport& report) {
    if (!game_companion_ || state_ != State::InRoom) return;
    if (sharing_ && active_spectate_frame_rate_ > 0) {
        if (active_spectate_frame_rate_ != 60) return;
        const auto screen =
            std::ranges::find(report.sent, kScreenStream, &SentStreamReport::stream);
        const bool congested = spectate_share_frame_rate_ == 60 && screen != report.sent.end() &&
                               spectate_shared_path_congested(*screen, report.paths);
        if (spectate_quality_hint_.sample(report.interval, congested))
            Q_EMIT spectateQualityHintRequested(true);
        return;
    }
    if (!report.video || watching_.isEmpty()) {
        quality_watched_peer_.reset();
        spectate_quality_hint_ = {};
        return;
    }
    if (quality_watched_peer_ != report.video->peer) {
        quality_watched_peer_ = report.video->peer;
        spectate_quality_hint_ = {};
        return;
    }
    if (spectate_quality_hint_.sample(report.interval,
                                      spectate_viewer_missing_pictures(*report.video)))
        Q_EMIT spectateQualityHintRequested(false);
}

void CallController::print_stats() {
    if (!printer_) return;
    printed_seconds_ += unsigned(stats_every_);
    std::fputs(report_text(printer_->report(), printed_seconds_).c_str(), stdout);
    std::fflush(stdout);
}

void CallController::log_quality(const std::vector<QualityEvent>& events) {
    for (const QualityEvent& event : events) {
        if (event.quality == Quality::Poor) {
            LOG_WARN("quality", event.text);
        } else {
            LOG_INFO("quality", event.text);
        }
    }
}

void CallController::log_stats() {
    if (!logger_) return;
    for (const std::string& line : report_lines(logger_->report())) LOG_INFO("stats", line);
}

}  // namespace ratcast::app
