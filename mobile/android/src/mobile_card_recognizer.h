#pragma once

#include <QImage>
#include <QVariantList>

#include <memory>

class MobileCardRecognizer {
public:
    explicit MobileCardRecognizer(const QString& catalogPath);
    ~MobileCardRecognizer();

    bool available() const;
    QVariantList read(const QImage& picture) const;

private:
    QVariantList readAtScale(const QImage& picture, int limit) const;
    struct Catalog;
    std::unique_ptr<Catalog> catalog_;
};
