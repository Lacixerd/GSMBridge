#include "Theme.h"
#include <QGuiApplication>
#include <QStyleHints>

bool Theme::isDark() {
  const QString forced = qEnvironmentVariable("GSMBRIDGE_THEME");  // light | dark; boşsa sistem teması
  if (!forced.isEmpty()) return forced == "dark";
  return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

QString Theme::styleSheet() {
  QString css = R"(
* { font-size: 13px; color: @text; }
QWidget#root, QStackedWidget { background: @bg; }
QWidget#sidebar { background: @side; border-right: 1px solid @line; }
QWidget#card { background: @card; border: 1px solid @line; border-radius: 12px; }
QWidget#topbar { background: @card; border-bottom: 1px solid @line; }
QLabel { background: transparent; }
QLabel#brand { font-size: 18px; font-weight: 700; }
QLabel#title { font-size: 15px; font-weight: 600; }
QLabel[role="muted"] { color: @muted; font-size: 12px; }
QLabel[role="error"] { color: @red; font-size: 12px; }
QLabel[chip="off"], QLabel[chip="ok"], QLabel[chip="warn"], QLabel[chip="bad"] {
  border-radius: 11px; padding: 4px 10px; font-size: 12px; font-weight: 600; }
QLabel[chip="off"] { background: @field; color: @muted; }
QLabel[chip="ok"] { background: @greenSoft; color: @green; }
QLabel[chip="warn"] { background: @amberSoft; color: @amber; }
QLabel[chip="bad"] { background: @redSoft; color: @red; }
QLabel[bubble="in"] { background: @field; border-radius: 12px; padding: 8px 12px; }
QLabel[bubble="out"] { background: @accent; color: #ffffff; border-radius: 12px; padding: 8px 12px; }
QFrame#banner { background: @accentSoft; border: 1px solid @accent; border-radius: 12px; }
QFrame#notice { background: @amberSoft; border: 1px solid @amber; border-radius: 12px; }
QPushButton { background: @field; border: 1px solid @line; border-radius: 8px; padding: 7px 14px; }
QPushButton:hover { border-color: @accent; }
QPushButton:focus { border-color: @accent; }
QPushButton:disabled { color: @disabled; border-color: @line; background: @field; }
QPushButton[kind="primary"] { background: @accent; color: #ffffff; border: 1px solid @accent; font-weight: 600; }
QPushButton[kind="green"] { background: @greenBtn; color: #ffffff; border: 1px solid @greenBtn; font-weight: 600; }
QPushButton[kind="red"] { background: @redBtn; color: #ffffff; border: 1px solid @redBtn; font-weight: 600; }
QPushButton[kind="primary"]:hover, QPushButton[kind="green"]:hover, QPushButton[kind="red"]:hover { border-color: @text; }
QPushButton[kind="primary"]:disabled, QPushButton[kind="green"]:disabled, QPushButton[kind="red"]:disabled {
  background: @field; color: @disabled; border-color: @line; }
QPushButton[kind="nav"] { background: transparent; border: 1px solid transparent; text-align: left; padding: 10px 12px; }
QPushButton[kind="nav"]:hover, QPushButton[kind="nav"]:focus { border-color: @line; }
QPushButton[kind="nav"]:checked { background: @accentSoft; color: @accentText; font-weight: 600; }
QPushButton[kind="key"] { font-size: 20px; border-radius: 12px; min-height: 40px; }
QLineEdit, QPlainTextEdit, QComboBox { background: @field; border: 1px solid @line; border-radius: 8px; padding: 7px 10px;
  selection-background-color: @accent; selection-color: #ffffff; }
QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus { border-color: @accent; }
QLineEdit#dial { font-size: 22px; padding: 10px; }
QPlainTextEdit#log { font-family: Menlo, Consolas, monospace; font-size: 12px; background: @card; }
QLineEdit#command { font-family: Menlo, Consolas, monospace; }
QComboBox::drop-down { border: none; width: 20px; }
QComboBox QAbstractItemView { background: @card; border: 1px solid @line; selection-background-color: @accentSoft; }
QListWidget { background: transparent; border: none; outline: none; }
QListWidget::item { border-radius: 8px; padding: 8px 10px; margin: 1px 0; }
QListWidget::item:hover { background: @field; }
QListWidget::item:selected { background: @accentSoft; color: @accentText; }
QScrollArea, QScrollArea > QWidget > QWidget#thread { background: transparent; border: none; }
QScrollBar:vertical { background: transparent; width: 8px; }
QScrollBar::handle:vertical { background: @line; border-radius: 4px; min-height: 30px; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; height: 0; }
QCheckBox { background: transparent; color: @muted; spacing: 8px; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid @muted; border-radius: 4px; background: @card; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; }
)";
  // Uzun ad önce: "@accent", "@accentSoft"un içini bozmasın.
  struct Color { const char *name, *light, *dark; };
  static const Color colors[] = {
    {"@accentSoft", "#e3ebff", "#22304f"}, {"@accentText", "#1f4fd1", "#a9c1ff"}, {"@accent", "#2f63e6", "#3f6fe8"},
    {"@greenSoft", "#dcf5e6", "#17392a"}, {"@greenBtn", "#17804a", "#1c8650"}, {"@green", "#12683b", "#6fdc9f"},
    {"@redSoft", "#fde4e4", "#472226"}, {"@redBtn", "#c93434", "#c93c3c"}, {"@red", "#b02525", "#ff9d9d"},
    {"@amberSoft", "#fdf0d5", "#40331a"}, {"@amber", "#835400", "#f3c469"},
    {"@disabled", "#9aa1b0", "#666d7d"}, {"@muted", "#5d6473", "#9aa2b4"}, {"@field", "#eef0f5", "#262b36"},
    {"@side", "#f6f7fa", "#14171d"}, {"@card", "#ffffff", "#1c2028"}, {"@line", "#d9dde6", "#343a47"},
    {"@text", "#1a1d24", "#e8ebf2"}, {"@bg", "#f1f3f7", "#171a21"}};
  for (const Color &c : colors) css.replace(c.name, isDark() ? c.dark : c.light);
  return css;
}
