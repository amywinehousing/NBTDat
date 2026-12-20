#include "dialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <cmath>
#include <stdexcept>

namespace nbt {
namespace {

void Buttons(QDialog& dialog, QFormLayout& layout, const QString& accept) {
  auto* buttons =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  buttons->button(QDialogButtonBox::Ok)->setText(accept);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  layout.addRow(buttons);
}

}

bool EditName(QWidget* parent, Tag& tag, const Tag* container) {
  QString name = tag.name;
  for (;;) {
    bool ok;
    name =
        QInputDialog::getText(parent, "Tag name", TypeName(tag.type) + " name",
                              QLineEdit::Normal, name, &ok);
    if (!ok) return false;
    bool duplicate = false;
    if (container) {
      for (const Tag& child : container->children) {
        if (&child != &tag && child.name == name) duplicate = true;
      }
    }
    if (duplicate) {
      QMessageBox::warning(parent, "Duplicate name",
                           "This compound already has a tag with that name.");
      continue;
    }
    try {
      CheckString(name);
      tag.name = name;
      return true;
    } catch (const std::exception& error) {
      QMessageBox::warning(parent, "Invalid name", error.what());
    }
  }
}

bool EditValue(QWidget* parent, Tag& tag) {
  QDialog dialog(parent);
  dialog.setWindowTitle("Edit " + TypeName(tag.type));
  QFormLayout form(&dialog);
  QLineEdit number;
  QPlainTextEdit text;
  QCheckBox hex("Hexadecimal");
  bool multiline = tag.IsArray() || tag.type == Type::kString;
  if (multiline) {
    if (tag.IsArray()) {
      form.addRow(
          new QLabel("Separate numbers with spaces, commas or new lines."));
      form.addRow(&hex);
      text.setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
      QObject::connect(&hex, &QCheckBox::toggled, [&](bool checked) {
        try {
          Tag converted;
          converted.type = tag.type;
          converted.SetValue(text.toPlainText(), !checked);
          text.setPlainText(converted.Value(checked));
        } catch (const std::exception& error) {
          QSignalBlocker blocker(&hex);
          hex.setChecked(!checked);
          QMessageBox::warning(&dialog, "Invalid array", error.what());
        }
      });
    }
    text.setPlainText(tag.Value());
    form.addRow(&text);
    dialog.resize(540, 340);
    text.setFocus();
  } else {
    number.setText(tag.bytes.isEmpty() ? "0" : tag.Value());
    number.selectAll();
    form.addRow("Value", &number);
    dialog.setMinimumWidth(340);
  }
  Buttons(dialog, form, "OK");
  while (dialog.exec()) {
    try {
      if (multiline && !text.document()->isModified() && !tag.IsArray())
        return true;
      tag.SetValue(multiline ? text.toPlainText() : number.text(),
                   hex.isChecked());
      return true;
    } catch (const std::exception& error) {
      QMessageBox::warning(parent, "Invalid value", error.what());
    }
  }
  return false;
}

bool Query::Matches(const Tag& tag) const {
  auto match = [&](const QString& data, const QString& token) {
    return exact ? data.compare(token, sensitivity) == 0
                 : data.contains(token, sensitivity);
  };
  if (type != Type::kEnd && tag.type != type) return false;
  if (!name.isEmpty() && !match(tag.name, name)) return false;
  if (tag.IsContainer()) return !replacement && value.isEmpty();
  return value.isEmpty() || match(tag.Value(), value);
}

bool Query::MatchesBelow(const Tag& tag) const {
  for (const Tag& child : tag.children) {
    if (Matches(child) || MatchesBelow(child)) return true;
  }
  return false;
}

bool FindDialog(QWidget* parent, Query& query, bool replace) {
  QDialog dialog(parent);
  dialog.setWindowTitle(replace ? "Find and replace" : "Find");
  dialog.setMinimumWidth(380);
  QFormLayout form(&dialog);
  QLineEdit name(query.name), value(query.value), replacement;
  QComboBox type;
  type.addItem("Any type");
  for (int i = 1; i <= int(Type::kShortArray); ++i)
    type.addItem(TypeName(Type(i)));
  type.setCurrentIndex(int(query.type));
  QCheckBox exact("Match whole fields"), sensitive("Match case");
  exact.setChecked(query.exact);
  sensitive.setChecked(query.sensitivity == Qt::CaseSensitive);
  form.addRow("Tag name", &name);
  form.addRow("Value", &value);
  form.addRow("Type", &type);
  form.addRow(&exact);
  form.addRow(&sensitive);
  if (replace) {
    replacement.setText(query.replacement.value_or(""));
    form.addRow("New value", &replacement);
    form.addRow(
        new QLabel("Confirm each replacement of the entire tag value."));
  }
  Buttons(dialog, form, "Find");
  if (!dialog.exec()) return false;
  query.name = name.text();
  query.value = value.text();
  query.type = Type(type.currentIndex());
  query.exact = exact.isChecked();
  query.sensitivity =
      sensitive.isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
  query.replacement.reset();
  if (replace) query.replacement = replacement.text();
  return true;
}

std::optional<QPoint> ChunkDialog(QWidget* parent) {
  QDialog dialog(parent);
  dialog.setWindowTitle("Chunk finder");
  QFormLayout form(&dialog);
  QComboBox units;
  units.addItems({"World block", "World chunk"});
  form.addRow("Coordinates", &units);
  QSpinBox x, z;
  for (auto* box : {&x, &z}) box->setRange(-30000000, 30000000);
  form.addRow("X", &x);
  form.addRow("Z", &z);
  QLabel info;
  form.addRow(&info);
  QPoint chunk;
  auto update = [&] {
    int scale = units.currentIndex() == 0 ? 16 : 1;
    chunk = QPoint(std::floor(double(x.value()) / scale),
                   std::floor(double(z.value()) / scale));
    info.setText(QString("Region (%1, %2)   Local chunk (%3, %4)")
                     .arg(std::floor(chunk.x() / 32.0))
                     .arg(std::floor(chunk.y() / 32.0))
                     .arg(chunk.x() & 31)
                     .arg(chunk.y() & 31));
  };
  QObject::connect(&units, qOverload<int>(&QComboBox::currentIndexChanged),
                   update);
  for (auto* box : {&x, &z})
    QObject::connect(box, qOverload<int>(&QSpinBox::valueChanged), update);
  update();
  Buttons(dialog, form, "Find");
  if (!dialog.exec()) return {};
  return chunk;
}

}
