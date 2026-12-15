#pragma once

class QListWidget;
class QWidget;

namespace studio {
void attach_thumbnails(QListWidget* list, int path_role);
void reset_thumbnails(QWidget* workspace);
}
