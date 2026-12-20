#ifndef NBTEXPLORER_DIALOGS_H_
#define NBTEXPLORER_DIALOGS_H_

#include <QPoint>
#include <optional>

#include "nbt.h"

class QWidget;

namespace nbt {

struct Query {
  QString name;
  QString value;
  Type type = Type::kEnd;
  Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
  bool exact = false;
  std::optional<QString> replacement;

  bool Matches(const Tag& tag) const;
  bool MatchesBelow(const Tag& tag) const;
};

bool EditValue(QWidget* parent, Tag& tag);
bool EditName(QWidget* parent, Tag& tag, const Tag* container);
bool FindDialog(QWidget* parent, Query& query, bool replace);
std::optional<QPoint> ChunkDialog(QWidget* parent);

}

#endif
