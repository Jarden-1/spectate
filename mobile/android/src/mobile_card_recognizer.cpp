#include "mobile_card_recognizer.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRectF>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
constexpr int side = 12;
constexpr int plane = side * side;
constexpr int dimensions = 3 * plane;
constexpr int coarseDimensions = 3 * 4 * 4;
using Signature = std::array<int8_t, dimensions>;
using Coarse = std::array<int16_t, coarseDimensions>;

Coarse coarse(const Signature& fine) {
    Coarse result{};
    for (int channel = 0; channel < 3; ++channel)
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                result[channel * 16 + (y / 3) * 4 + (x / 3)] +=
                    fine[channel * plane + y * side + x];
    return result;
}

template <typename T, size_t n>
int similarity(const std::array<T, n>& a, const std::array<T, n>& b) {
    int dot = 0;
    for (size_t i = 0; i < n; ++i) dot += int(a[i]) * int(b[i]);
    return dot;
}

Signature describe(const QImage& image, QRect region) {
    const auto patch =
        image.copy(region).scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::array<int, dimensions> pixels{};
    for (int y = 0; y < side; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(patch.constScanLine(y));
        for (int x = 0; x < side; ++x) {
            const int index = y * side + x;
            pixels[index] = qRed(row[x]);
            pixels[plane + index] = qGreen(row[x]);
            pixels[2 * plane + index] = qBlue(row[x]);
        }
    }
    Signature result{};
    for (int channel = 0; channel < 3; ++channel) {
        const auto begin = pixels.begin() + channel * plane;
        int total = 0, squared = 0;
        for (auto it = begin; it != begin + plane; ++it) {
            total += *it;
            squared += *it * *it;
        }
        const float mean = float(total) / plane;
        const float norm = std::sqrt(std::max(1.f, squared - mean * total));
        for (int i = 0; i < plane; ++i)
            result[channel * plane + i] = int8_t(std::lround(120.f * (begin[i] - mean) / norm));
    }
    return result;
}

int contrast(QRgb a, QRgb b) {
    return std::abs(qRed(a) - qRed(b)) + std::abs(qGreen(a) - qGreen(b)) +
           std::abs(qBlue(a) - qBlue(b));
}

// Nameplates are often wider than the portrait, with no closed border.
// Collect pale glyphs on dark backgrounds. Limit both component and match
// counts so the cost of a busy scene is bounded.
using Title = std::array<int8_t, 48 * 12>;

Title titleSignature(const QImage& input) {
    auto mask = input.scaled(48, 12, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    Title title{};
    double sum = 0, squares = 0;
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 48; ++x) {
            const int value = mask.constScanLine(y)[x];
            sum += value;
            squares += value * value;
        }
    }
    const double mean = sum / title.size();
    const double scale = 120.0 / std::sqrt(std::max(1., squares - sum * mean));
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 48; ++x)
            title[y * 48 + x] = int8_t(std::lround((mask.constScanLine(y)[x] - mean) * scale));
    return title;
}

std::vector<QRect> nameplates(const QImage& image, QImage& mask) {
    mask = QImage(image.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        auto* out = mask.scanLine(y);
        for (int x = 0; x < image.width(); ++x)
            out[x] = qRed(row[x]) >= 185 && qGreen(row[x]) >= 157 && qBlue(row[x]) >= 90 ? 255 : 0;
    }
    QImage left = mask.copy();
    std::vector<QPoint> queue;
    std::vector<QRect> plates;
    const int gap = std::clamp(image.height() / 115, 3, 6);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (!left.scanLine(y)[x]) continue;
            queue.clear();
            queue.emplace_back(x, y);
            left.scanLine(y)[x] = 0;
            QRect area(x, y, 1, 1);
            for (size_t i = 0; i < queue.size(); ++i) {
                const auto p = queue[i];
                area |= QRect(p, QSize(1, 1));
                for (int j = std::max(0, p.y() - 2); j <= std::min(image.height() - 1, p.y() + 2);
                     ++j) {
                    auto* row = left.scanLine(j);
                    for (int k = std::max(0, p.x() - gap);
                         k <= std::min(image.width() - 1, p.x() + gap); ++k) {
                        if (!row[k]) continue;
                        row[k] = 0;
                        queue.emplace_back(k, j);
                    }
                }
            }
            const int h = area.height(), w = area.width();
            if (h >= 8 && h <= 40 && w >= h * 1.6 && w <= 15 * h &&
                queue.size() > size_t(w * h / 6) && queue.size() < size_t(w * h * 2 / 3))
                plates.push_back(area);
            if (plates.size() >= 32) return plates;
        }
    }
    return plates;
}

struct Edge {
    int x;
    int top;
    int bottom;
    int strength;
};

struct Candidate {
    QRect bounds;
    int strength;
};

double overlap(QRect one, QRect two) {
    const auto common = one.intersected(two);
    return double(common.width() * common.height()) /
           std::max(1, std::min(one.width() * one.height(), two.width() * two.height()));
}

// Find near-vertical frame edges, then pair parallel edges with comparable spans.
// This uses the current frame rather than fixed battle-board slots.
std::vector<Candidate> proposals(const QImage& image) {
    const int width = image.width(), height = image.height();
    const int minimumHeight = std::max(15, height / 19);
    const int maximumHeight = std::min(height - 2, std::max(36, height * 3 / 4));
    std::vector<Edge> edges;
    for (int x = 2; x < width - 2; x += 2) {
        int top = 0, last = -1, count = 0, strength = 0;
        for (int y = 2; y < height; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            const int difference = contrast(row[x - 2], row[x + 2]);
            if (difference >= 75 && y < height - 1) {
                if (!count) top = y;
                last = y;
                strength += std::min(180, difference);
                ++count;
                continue;
            }
            if (!count || (y - last <= 5 && y < height - 1)) continue;
            const int span = last - top + 1;
            if (span >= minimumHeight && span <= maximumHeight && count * 5 >= span * 3)
                edges.push_back({x, top, last, strength / span});
            count = strength = 0;
        }
    }

    std::vector<Candidate> candidates;
    for (size_t begin = 0; begin < edges.size(); ++begin) {
        const auto& a = edges[begin];
        for (size_t end = begin + 1; end < edges.size(); ++end) {
            const auto& b = edges[end];
            const int w = b.x - a.x;
            if (w < 13) continue;
            if (w > width / 3) break;
            const int top = std::max(a.top, b.top);
            const int bottom = std::min(a.bottom, b.bottom);
            const int h = bottom - top + 1;
            if (h < minimumHeight || w * 5 < h || w * 4 > h * 7 ||
                h * 5 < (std::max(a.bottom, b.bottom) - std::min(a.top, b.top) + 1) * 3)
                continue;
            const QRect area(a.x, top, w, h);
            // Dense boards produce many pairs spanning several adjacent cards.
            // Prefer a closed border and a single 1/2/3-slot rectangle.
            const auto border = [&](int y) {
                int best = 0;
                for (int d = -3; d <= 3; ++d) {
                    const int line = y + d;
                    if (line < 1 || line >= height - 1) continue;
                    const auto* above =
                        reinterpret_cast<const QRgb*>(image.constScanLine(line - 1));
                    const auto* below =
                        reinterpret_cast<const QRgb*>(image.constScanLine(line + 1));
                    int hits = 0;
                    for (int i = 1; i < 10; ++i) {
                        const int x = a.x + w * i / 10;
                        hits += contrast(above[x], below[x]) > 80;
                    }
                    best = std::max(best, hits);
                }
                return best;
            };
            const int aspect = w * 100 / h;
            const int delta =
                std::min({std::abs(aspect - 50), std::abs(aspect - 100), std::abs(aspect - 150)});
            const int score =
                a.strength + b.strength + std::min(h, height / 3) / 2 +
                (width >= height ? (border(top) + border(bottom)) * 7 - 3 * delta : 0);
            candidates.push_back({area, score});
        }
    }
    std::ranges::sort(candidates, std::greater{}, &Candidate::strength);
    std::vector<Candidate> selected;
    for (const auto& candidate : candidates) {
        const auto similar = [&](const Candidate& existing) {
            const auto& a = existing.bounds;
            const auto& b = candidate.bounds;
            return overlap(a, b) > .85 &&
                   std::abs(a.width() - b.width()) <= std::min(a.width(), b.width()) / 5 &&
                   std::abs(a.height() - b.height()) <= std::min(a.height(), b.height()) / 5;
        };
        if (std::ranges::any_of(selected, similar)) continue;
        selected.push_back(candidate);
        if (selected.size() >= 56) break;
    }
    return selected;
}
}  // namespace

struct MobileCardRecognizer::Catalog {
    struct Samples {
        // The coarse pass is linear. Keep the much larger signatures out of it.
        std::vector<Coarse> quick;
        std::vector<Signature> full;
        std::vector<int> card;
    };
    std::vector<QVariantMap> cards;
    std::array<Samples, 2> samplesByKind;
    struct Label {
        int card;
        int length;
        Title signature;
    };
    std::vector<Label> labels;

    int readTitle(const QImage& mask, QRect area) const {
        const auto query = titleSignature(mask.copy(area));
        int best = 0, second = 0, winner = -1;
        const double aspect = double(area.width()) / area.height();
        for (const auto& label : labels) {
            if (aspect < label.length * .8 || aspect > label.length * 1.35) continue;
            const int score = similarity(query, label.signature);
            if (label.card == winner ||
                (winner >= 0 && score >= best - 1350 &&
                 cards[label.card].value("name") == cards[winner].value("name") &&
                 cards[label.card].value("kind") == cards[winner].value("kind") &&
                 cards[label.card].value("details") == cards[winner].value("details"))) {
                best = std::max(score, best);
            } else if (score > best) {
                second = best;
                best = score;
                winner = label.card;
            } else
                second = std::max(second, score);
        }
        return best >= 7400 && best - second >= 1350 ? winner : -1;
    }

    struct Match {
        int card = -1;
        int score = 0;
    };

    Match identify(const Signature& query, bool small) const {
        const auto& samples = samplesByKind[small];
        const Coarse search = coarse(query);
        struct Choice {
            int score = 0;
            size_t index = 0;
        };
        std::array<Choice, 16> shortlist{};
        for (size_t i = 0; i < samples.quick.size(); ++i) {
            const int score = similarity(search, samples.quick[i]);
            if (score <= shortlist.back().score) continue;
            const auto pos =
                std::ranges::find_if(shortlist, [score](Choice v) { return score > v.score; });
            std::copy_backward(pos, shortlist.end() - 1, shortlist.end());
            *pos = {score, i};
        }
        Match best, second;
        for (const auto& entry : shortlist) {
            if (!entry.score) break;
            const int card = samples.card[entry.index];
            const int score = similarity(query, samples.full[entry.index]);
            if (card == best.card) {
                best.score = std::max(best.score, score);
            } else if (score > best.score) {
                second = best;
                best = {card, score};
            } else if (score > second.score) {
                second = {card, score};
            }
        }
        // A clear winner avoids showing a different card when artwork is ambiguous.
        if (best.score < (small ? 30600 : 29800) || best.score - second.score < 3200) return {};
        return best;
    }
};

MobileCardRecognizer::MobileCardRecognizer(const QString& path)
    : catalog_(std::make_unique<Catalog>()) {
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly) || input.size() > 26 * 1024 * 1024) return;
    const auto data = QJsonDocument::fromJson(input.readAll()).array();
    const QRegularExpression idPattern(QStringLiteral("^[a-f0-9]{32}$"));
    for (const auto& value : data) {
        const auto card = value.toObject();
        const auto id = card.value(QStringLiteral("id")).toString();
        const auto name = card.value(QStringLiteral("name")).toString().left(100);
        const auto details = card.value(QStringLiteral("details")).toString().left(500);
        if (!idPattern.match(id).hasMatch() || name.isEmpty() || details.isEmpty()) continue;
        const int index = int(catalog_->cards.size());
        const bool skill = card.value(QStringLiteral("skill")).toBool();
        auto kind = card.value(QStringLiteral("kind")).toString();
        if (kind != "event" && kind != "monster") kind = skill ? "skill" : "item";
        for (const auto& sample : card.value("titleMasks").toArray()) {
            const auto mask = QByteArray::fromBase64(sample.toString().toLatin1());
            if (mask.size() != 48 * 12) continue;
            const QImage title(reinterpret_cast<const uchar*>(mask.constData()), 48, 12, 48,
                               QImage::Format_Grayscale8);
            catalog_->labels.push_back({index, int(name.size()), titleSignature(title)});
        }
        QVariantMap payload{{QStringLiteral("id"), id},          {QStringLiteral("artId"), id},
                            {QStringLiteral("name"), name},      {QStringLiteral("kind"), kind},
                            {QStringLiteral("skill"), skill},    {QStringLiteral("tier"), 0},
                            {QStringLiteral("details"), details}};
        catalog_->cards.push_back(std::move(payload));
        for (const auto& sample : card.value(QStringLiteral("samples")).toArray()) {
            const auto bytes = QByteArray::fromBase64(sample.toString().toLatin1());
            if (bytes.size() != dimensions) continue;
            Signature fine;
            std::copy(bytes.begin(), bytes.end(), fine.begin());
            auto& samples = catalog_->samplesByKind[skill];
            samples.quick.push_back(coarse(fine));
            samples.full.push_back(fine);
            samples.card.push_back(index);
        }
    }
}

MobileCardRecognizer::~MobileCardRecognizer() = default;

bool MobileCardRecognizer::available() const {
    return !catalog_->samplesByKind[0].quick.empty() || !catalog_->samplesByKind[1].quick.empty();
}

QVariantList MobileCardRecognizer::read(const QImage& picture) const {
    if (!available() || picture.isNull() || picture.width() < 96 || picture.height() < 96)
        return {};
    QVariantList cards;
    if (!catalog_->labels.empty()) {
        const auto scene = picture.convertToFormat(QImage::Format_RGB32);
        QImage mask;
        for (auto area : nameplates(scene, mask)) {
            const int index = catalog_->readTitle(mask, area);
            if (index < 0) continue;
            const double w = scene.width(), h = scene.height();
            area = area.adjusted(-3, -3, 3, 3).intersected(scene.rect());
            auto card = catalog_->cards[index];
            card.insert("rect", QVariantList{area.x() / w, area.y() / h, area.width() / w,
                                             area.height() / h});
            cards.append(card);
            if (cards.size() == 16) return cards;
        }
    }
    for (const auto& card : readAtScale(picture, 640)) {
        cards.append(card);
        if (cards.size() == 16) return cards;
    }
    if (cards.size() >= 16 || std::max(picture.width(), picture.height()) <= 640) return cards;

    // A wide card can match at 640 while the next card only has a visible
    // border at 800. Combine by location, not id (duplicates are legal).
    const auto rect = [](const QVariant& card) {
        const auto r = card.toMap().value(QStringLiteral("rect")).toList();
        return QRectF(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble());
    };
    for (const auto& card : readAtScale(picture, 800)) {
        const QRectF candidate = rect(card);
        const auto same = [&](const QVariant& existing) {
            const QRectF other = rect(existing);
            return candidate.intersects(other) && other.height() >= candidate.height() * .5 &&
                   (candidate.contains(other.center()) || other.contains(candidate.center()));
        };
        if (!std::ranges::any_of(cards, same)) cards.append(card);
        if (cards.size() >= 16) break;
    }
    return cards;
}

QVariantList MobileCardRecognizer::readAtScale(const QImage& picture, int limit) const {
    QImage scene = picture;
    if (scene.width() > limit || scene.height() > limit)
        scene = scene.scaled(limit, limit, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    scene = scene.convertToFormat(QImage::Format_RGB32);
    const auto candidates = proposals(scene);
    struct Located {
        QRect area;
        Catalog::Match match;
    };
    std::vector<Located> matched;
    for (const auto& candidate : candidates) {
        const auto& bounds = candidate.bounds;
        const bool small =
            bounds.height() * 12 < scene.height() * 2 && bounds.width() * 5 > bounds.height() * 3;
        if (!small && (bounds.width() * 100 < bounds.height() * 26 ||
                       bounds.height() * 10 < std::min(scene.width(), scene.height())))
            continue;
        if (std::ranges::any_of(matched, [&](const Located& hit) {
                return hit.match.score > 36000 && overlap(hit.area, bounds) > .8;
            }))
            continue;
        const int horizontal = std::max(1, bounds.width() / 10);
        const int vertical = std::max(1, bounds.height() / 10);
        const auto center =
            describe(scene, bounds.adjusted(horizontal, vertical, -horizontal, -vertical));
        auto match = catalog_->identify(center, small);
        // On a wide mobile board, a medium/large item may be shorter
        // than the skill height threshold. Never classify by height alone.
        const bool itemSized = bounds.height() * 10 >= std::min(scene.width(), scene.height());
        if (small && itemSized && match.card < 0) match = catalog_->identify(center, false);
        if (itemSized && match.card < 0) {
            const int inset = std::max(1, bounds.height() / 24);
            match = catalog_->identify(
                describe(scene, bounds.adjusted(inset, inset, -inset, -inset)), false);
        }
        if (itemSized && match.card < 0) {
            const auto alternate = catalog_->identify(
                describe(scene, bounds.adjusted(horizontal, vertical, -horizontal, -2 * vertical)),
                false);
            if (alternate.score > match.score) match = alternate;
        }
        if (match.card >= 0) matched.push_back({bounds, match});
    }
    std::ranges::sort(matched, [](const Located& one, const Located& two) {
        return one.match.score > two.match.score;
    });
    QVariantList result;
    std::vector<QRect> chosen;
    for (const auto& candidate : matched) {
        const auto& bounds = candidate.area;
        if (std::ranges::any_of(chosen, [&](QRect area) { return overlap(area, bounds) > .55; }))
            continue;
        chosen.push_back(bounds);
        QVariantMap card = catalog_->cards[candidate.match.card];
        const double width = scene.width(), height = scene.height();
        card.insert(QStringLiteral("rect"),
                    QVariantList{bounds.x() / width, bounds.y() / height, bounds.width() / width,
                                 bounds.height() / height});
        result.append(card);
        if (result.size() == 16) break;
    }
    return result;
}
