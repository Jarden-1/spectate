#include "call_pictures.h"

#include <QVariantMap>

#include <algorithm>
#include <array>
#include <utility>

#include "librats/util/logger.h"

namespace ratcast::app {

// ── The devices ─────────────────────────────────────────────────────────────
//
// Kept in the settings as devices/<device>/id and devices/<device>/name, for
// those not the default.

namespace {

/// A device chosen as the log names it: by its name, or the system's default.
std::string device_named(const QString& id, const QString& name) {
    if (id.isEmpty()) return "the default";
    return '"' + (name.isEmpty() ? id : name).toStdString() + '"';
}

/// What was listed; nothing if it could not be.
template <typename Info>
std::vector<Info> or_none(Result<std::vector<Info>> listed) {
    return listed ? std::move(*listed) : std::vector<Info>{};
}

/// Where the settings keep the choice of each device.
QString device_group(int device) {
    static constexpr std::array kGroups{"devices/microphone", "devices/speaker", "devices/camera"};
    return QString::fromLatin1(kGroups[size_t(device)]);
}

/// `devices` as QML lists them.
template <typename Info>
QVariantList to_variant(const std::vector<Info>& devices) {
    QVariantList list;
    for (const Info& device : devices) {
        list.push_back(QVariantMap{{QStringLiteral("id"), QString::fromStdString(device.id)},
                                   {QStringLiteral("name"), QString::fromStdString(device.name)}});
    }
    return list;
}

}  // namespace

std::string CallController::chosen_id(Device device) const {
    return chosen_[device].id.toStdString();
}

std::string CallController::device_name(Device device) const {
    const Chosen& chosen = chosen_[device];
    return device_named(chosen.id, chosen.name);
}

void CallController::listDevices() {
    device_failures_ = 0;
    const auto listed = [this](const auto& list, int bit) -> QVariantList {
        if (list) {
            const auto result = list();
            if (result) return to_variant(*result);
        }
        device_failures_ |= bit;
        return {};
    };
    listed_ = {listed(environment_.list_microphones, 1), listed(environment_.list_speakers, 2),
               listed(environment_.list_cameras, 4)};
    // The one chosen, while it is not there: shown all the same, as it was.
    for (int device = 0; device < kDevices; ++device) {
        const Chosen& chosen = chosen_[device];
        QVariantList& list = listed_[device];
        if (chosen.id.isEmpty() || std::ranges::any_of(list, [&](const QVariant& listed) {
                return listed.toMap().value(QStringLiteral("id")) == chosen.id;
            })) {
            continue;
        }
        list.push_back(QVariantMap{{QStringLiteral("id"), chosen.id},
                                   {QStringLiteral("name"), chosen.name},
                                   {QStringLiteral("missing"), true}});
    }
    Q_EMIT devicesChanged();
}

void CallController::load_devices() {
    chosen_ = {};
    if (environment_.settings) {
        const std::unique_ptr<QSettings> settings = environment_.settings();
        for (int device = 0; device < kDevices; ++device) {
            const QString group = device_group(device);
            chosen_[device] = {settings->value(group + QStringLiteral("/id")).toString(),
                               settings->value(group + QStringLiteral("/name")).toString()};
        }
    }
    Q_EMIT microphoneDeviceChanged();
    Q_EMIT speakerDeviceChanged();
    Q_EMIT cameraDeviceChanged();
}

void CallController::choose(Device device, const QString& id) {
    if (id == chosen_[device].id) return;
    QString name;
    for (const QVariant& listed : std::as_const(listed_[device])) {
        const QVariantMap map = listed.toMap();
        if (map.value(QStringLiteral("id")) == id)
            name = map.value(QStringLiteral("name")).toString();
    }
    chosen_[device] = {id, name.isEmpty() ? id : name};
    LOG_INFO("app", device_group(device).toStdString() << " chosen: " << device_name(device));
    if (environment_.settings) {
        const std::unique_ptr<QSettings> settings = environment_.settings();
        const QString group = device_group(device);
        if (id.isEmpty()) {
            settings->remove(group);
        } else {
            settings->setValue(group + QStringLiteral("/id"), id);
            settings->setValue(group + QStringLiteral("/name"), chosen_[device].name);
        }
    }
    switch (device) {
        case Microphone:
            Q_EMIT microphoneDeviceChanged();
            // Sent anew from the one chosen; the others hear a moment's gap.
            if (call_) {
                call_->unpublish(kVoiceStream);
                start_microphone();
            }
            break;
        case Speaker:
            Q_EMIT speakerDeviceChanged();
            if (call_) switch_speaker();
            break;
        case Camera:
            Q_EMIT cameraDeviceChanged();
            if (call_ && camera_) {
                call_->unpublish(kCameraStream);
                start_camera();
            }
            break;
        case kDevices: break;
    }
}

void CallController::switch_speaker() {
    std::unique_ptr<AudioOutput> device =
        environment_.open_speaker ? environment_.open_speaker(chosen_id(Speaker)) : nullptr;
    if (!device || !speaker_) {
        set_notice(tr("That speaker cannot be used."));
        return;
    }
    if (Result<void> switched = speaker_->switch_to(voice_->speaker(std::move(device)));
        !switched) {
        set_notice(tr("That speaker cannot be used (%1).")
                       .arg(QString::fromLatin1(to_string(switched.error()))));
        return;
    }
    // The echo the microphone is cleaned of is what this one plays now.
    if (environment_.open_system_sound) {
        call_->unpublish(kVoiceStream);
        start_microphone();
    }
}

// ── The camera ──────────────────────────────────────────────────────────────

void CallController::setCamera(bool on) {
    if (on == camera_) return;
    if (!on) {
        camera_off();
        return;
    }
    camera_ = true;
    Q_EMIT cameraChanged();
    if (call_) start_camera();
}

void CallController::start_camera() {
    if (!environment_.ask_camera) {
        open_camera();
        return;
    }
    environment_.ask_camera([self = QPointer(this), turn = ++camera_turn_](bool allowed) {
        // Turned off, or on again, or the room left, since: not this answer's.
        if (!self || self->camera_turn_ != turn || !self->camera_ || !self->call_) return;
        if (!allowed) {
            self->camera_off(tr("The camera is not allowed."));
            return;
        }
        // Seen with the app in the background as well, from now on.
        if (self->in_call_) self->in_call_->update();
        self->open_camera();
    });
}

void CallController::open_camera() {
    // The one opened: the one chosen, or the first there is.
    if (environment_.list_cameras) {
        const auto cameras = or_none(environment_.list_cameras());
        const std::string chosen = chosen_id(Camera);
        const auto found = std::ranges::find(cameras, chosen, &CameraInfo::id);
        const auto opened = found != cameras.end() ? found : cameras.begin();
        const bool mirrored = opened == cameras.end() || opened->facing != CameraFacing::Back;
        if (mirrored != camera_mirrored_) {
            camera_mirrored_ = mirrored;
            Q_EMIT cameraMirroredChanged();
        }
    }
    std::unique_ptr<VideoSource> device =
        environment_.open_camera ? environment_.open_camera(chosen_id(Camera)) : nullptr;
    if (!device) {
        camera_off(tr("There is no camera."));
        return;
    }
    std::unique_ptr<VideoSource> seen = with_preview(
        std::move(device),
        [pictures = preview_pictures_](const VideoFrame& picture) { (*pictures)(picture); });
    if (Result<VideoPublisher*> published = publish_camera(*call_, std::move(seen)); !published) {
        camera_off(tr("The camera cannot be used (%1).")
                       .arg(QString::fromLatin1(to_string(published.error()))));
    }
}

void CallController::camera_off(QString notice) {
    ++camera_turn_;
    if (call_) call_->unpublish(kCameraStream);
    if (preview_) preview_->clear();
    if (!notice.isEmpty()) set_notice(std::move(notice));
    if (!camera_) return;
    camera_ = false;
    Q_EMIT cameraChanged();
}

}  // namespace ratcast::app
