#pragma once
#include "BridgeClient.h"
#include "History.h"
#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

class DemoDevice;
class QBoxLayout;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  explicit MainWindow(const QString &historyPath, QWidget *parent = nullptr);

  BridgeClient &client() { return client_; }
  void connectTo(const QString &port);
  void startDemo(DemoDevice *device);

private:
  QWidget *buildSidebar();
  QWidget *buildTopBar();
  QWidget *buildBanners();
  QWidget *buildMessages();
  QWidget *buildPhone();
  QWidget *buildTerminal();

  void refreshPorts();
  void toggleConnection();
  void onClosed(const QString &reason);
  void onEvent(const QJsonObject &event);
  void onFinished(int id, const QJsonObject &response);
  void onStatus(const QJsonObject &status);
  void onCall(const QString &state, const QString &number, const QString &reason);
  void updateUi();
  void notify(const QString &text, bool error);

  void sendPin();
  void sendSms();
  void dial();
  void showNumber(const QString &number);  // sohbeti aç
  void reloadConversations();
  void reloadThread();
  void updateComposer();
  void reloadCalls();
  void checkHistory();  // kayıt sorunu varsa göster
  void appendLog(const QString &text, const QString &kind);
  void runTerminalCommand();
  bool eventFilter(QObject *object, QEvent *event) override;
  void changeEvent(QEvent *event) override;

  BridgeClient client_;
  History history_;
  QPointer<DemoDevice> demo_;

  // Cihaz durumu
  QString modem_, network_, operator_;
  int signal_ = 0, voltage_ = 0;
  bool denied_ = false;

  struct {
    QString state, number;  // state boş: arama yok
    bool outgoing = false;
    QDateTime started, answered;
  } call_;

  QHash<int, qint64> pendingSms_;  // komut id -> mesaj id
  QHash<int, QString> pendingText_;
  int pinId_ = 0;
  QHash<QString, int> unread_;
  QString thread_;
  QStringList commandHistory_;
  int commandIndex_ = 0;
  bool styling_ = false;

  QStackedWidget *pages_;
  QButtonGroup *nav_;
  QComboBox *ports_;
  QPushButton *connect_, *refresh_, *demoCall_;
  QLabel *modemChip_, *networkChip_, *signalChip_, *voltageChip_, *message_;
  QFrame *callBanner_, *pinBanner_, *notice_;
  QLabel *callText_, *noticeText_, *pinText_;
  QPushButton *answer_, *hangup_, *pinButton_;
  QLineEdit *pin_;
  QListWidget *conversations_, *calls_;
  QLineEdit *recipient_, *dialNumber_, *command_;
  QScrollArea *threadArea_;
  QVBoxLayout *threadLayout_;
  QPlainTextEdit *composer_, *log_;
  QLabel *counter_;
  QPushButton *sendButton_, *dialButton_;
  QCheckBox *showQuiet_;
  QTimer statusTimer_, portTimer_, callTimer_, messageTimer_;
};
