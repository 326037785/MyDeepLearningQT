#pragma once

#include <QWidget>

namespace studio {

// Developer-only composition of production widgets with in-memory sample data.
class ComponentGallery final : public QWidget {
public:
    explicit ComponentGallery(QWidget* parent = nullptr);
};

} // namespace studio
