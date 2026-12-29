#include "MainWindow.h"
#include "DemoDevice.h"
#include "Sms.h"
#include "Theme.h"
#include <QtWidgets>
#include <QJsonDocument>
#include <QSerialPortInfo>

namespace {

const char *DEMO_PORT = "demo";

QLabel *label(const QString &text = {}, const char *role = nullptr) {
  auto *l = new QLabel(text);
  l->setTextFormat(Qt::PlainText);  // gelen SMS'teki HTML yorumlanmasın
  if (role) l->setProperty("role", role);
  return l;
}

QPushButton *button(const QString &text, const char *kind = nullptr) {
  auto *b = new QPushButton(text);
  b->setAutoDefault(false);
  if (kind) b->setProperty("kind", kind);
  return b;
}

QFrame *card(const char *name = "card") {
  auto *f = new QFrame;
  f->setObjectName(name);
  return f;
}

void setChip(QLabel *chip, const QString &text, const char *kind) {
  if (chip->property("chip").toString() != kind) {
    chip->setProperty("chip", kind);
    chip->style()->unpolish(chip);
    chip->style()->polish(chip);
  }
  chip->setText(text);
  chip->setVisible(!text.isEmpty());
  chip->updateGeometry();
}

QString modemText(const QString &s) {
  static const QHash<QString, QString> t{
    {"offline", "Modül cevap vermiyor"}, {"starting", "Modül başlıyor"}, {"sim_pin_required", "SIM PIN gerekli"},
    {"sim_puk_required", "SIM kilitli (PUK)"}, {"sim_error", "SIM kart yok/okunmuyor"}, {"ready", "Modül hazır"},
    {"restarted", "Modül resetlendi"}};
  return t.value(s, s);
}

QString networkText(const QString &s) {
  static const QHash<QString, QString> t{
    {"not_registered", "Şebeke yok"}, {"registered", "Şebekeye bağlı"}, {"searching", "Şebeke aranıyor"},
    {"denied", "Şebeke reddetti"}, {"roaming", "Dolaşımda"}, {"unknown", "Şebeke bilinmiyor"}};
  return t.value(s, s);
}

QString callText(const QString &s) {
  static const QHash<QString, QString> t{{"dialing", "Aranıyor"}, {"ringing", "Çalıyor"}, {"active", "Görüşme"},
                                         {"held", "Beklemede"}, {"incoming", "Gelen arama"}};
  return t.value(s, s);
}

QString errorText(const QJsonObject &r) {
  static const QHash<QString, QString> t{
    {"busy", "Cihaz başka bir işlem yapıyor"}, {"unknown_command", "Bilinmeyen komut"},
    {"line_too_long", "Komut çok uzun"}, {"not_ready", "Modül bu işlem için hazır değil"},
    {"timeout", "Modül zamanında cevap vermedi"}, {"modem_error", "Modül hata verdi"},
    {"cme_error", "Modül hatası"}, {"cms_error", "SMS hatası"}, {"call_failed", "Arama kurulamadı"},
    {"call_in_progress", "Zaten bir arama var"}, {"no_incoming_call", "Gelen arama yok"},
    {"bad_number", "Numara geçersiz"}, {"bad_pin", "PIN 4-8 rakam olmalı"}, {"text_empty", "Mesaj boş"},
    {"text_too_long", "Mesaj çok uzun"}, {"no_response", "Arduino cevap vermedi"},
    {"device_reset", "Arduino işlem sırasında resetlendi"}, {"disconnected", "Bağlantı koptu"},
    {"not_sent", "Bağlantı yok, komut gönderilmedi"}};
  QString text = t.value(r["error"].toString(), r["error"].toString());
  if (r.contains("code")) text += QString(" (%1 %2)").arg(r["error"] == "cms_error" ? "CMS" : "CME").arg(r["code"].toInt());
  return text;
}

bool registered(const QString &network) { return network == "registered" || network == "roaming"; }

QString duration(qint64 seconds) {
  return QString("%1:%2").arg(seconds / 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
}

QString shortTime(const QDateTime &t) {
  return t.date() == QDate::currentDate() ? t.toString("HH:mm") : t.toString("dd.MM.yyyy HH:mm");
}

QString displayNumber(const QString &n) { return n.isEmpty() ? QString("Gizli numara") : n; }

}  // namespace

// ---------------------------------------------------------------- kurulum

MainWindow::MainWindow(const QString &historyPath, QWidget *parent) : QMainWindow(parent) {
  setWindowTitle("GSMBridge");
  resize(1060, 700);
  setMinimumSize(880, 600);

  auto *root = new QWidget;
  root->setObjectName("root");
  auto *columns = new QHBoxLayout(root);
  columns->setContentsMargins(0, 0, 0, 0);
  columns->setSpacing(0);
  columns->addWidget(buildSidebar());
  auto *main = new QVBoxLayout;
  main->setSpacing(0);
  main->addWidget(buildTopBar());
  main->addWidget(buildBanners());
  pages_ = new QStackedWidget;
  pages_->addWidget(buildMessages());
  pages_->addWidget(buildPhone());
  pages_->addWidget(buildTerminal());
  main->addWidget(pages_, 1);
  columns->addLayout(main, 1);
  setCentralWidget(root);

  connect(nav_, &QButtonGroup::idClicked, pages_, &QStackedWidget::setCurrentIndex);
  connect(&client_, &BridgeClient::deviceEvent, this, &MainWindow::onEvent);
  connect(&client_, &BridgeClient::finished, this, &MainWindow::onFinished);
  connect(&client_, &BridgeClient::closed, this, &MainWindow::onClosed);
  connect(&client_, &BridgeClient::lineSent, this, [this](const QString &line, bool quiet) {
    if (!quiet || showQuiet_->isChecked()) appendLog("> " + line, "sent");
  });
  connect(&client_, &BridgeClient::lineReceived, this, [this](const QString &line, bool quiet) {
    if (quiet && !showQuiet_->isChecked()) return;
    appendLog(line, line.contains("\"ok\":false") ? "error" : line.contains("\"type\":\"response\"") ? "ok" : "event");
  });

  statusTimer_.setInterval(30000);
  connect(&statusTimer_, &QTimer::timeout, this, [this] { if (client_.isIdle()) client_.send("status", false, true); });
  portTimer_.start(2000);
  connect(&portTimer_, &QTimer::timeout, this, [this] { if (!client_.isOpen()) refreshPorts(); });
  callTimer_.setInterval(1000);
  connect(&callTimer_, &QTimer::timeout, this, &MainWindow::updateUi);
  messageTimer_.setSingleShot(true);
  connect(&messageTimer_, &QTimer::timeout, message_, &QLabel::clear);

  setStyleSheet(Theme::styleSheet());
  history_.open(historyPath);
  checkHistory();
  reloadConversations();
  reloadThread();
  reloadCalls();
  refreshPorts();
  updateComposer();
  updateUi();
}

QWidget *MainWindow::buildSidebar() {
  auto *side = new QFrame;
  side->setObjectName("sidebar");
  side->setFixedWidth(220);
  auto *box = new QVBoxLayout(side);
  box->setContentsMargins(14, 18, 14, 14);
  box->setSpacing(6);
  auto *brand = label("GSMBridge");
  brand->setObjectName("brand");
  box->addWidget(brand);
  box->addSpacing(12);

  nav_ = new QButtonGroup(this);
  int id = 0;
  for (const char *name : {"Mesajlar", "Telefon", "Terminal"}) {
    auto *b = button(name, "nav");
    b->setCheckable(true);
    b->setChecked(id == 0);
    nav_->addButton(b, id++);
    box->addWidget(b);
  }
  box->addStretch();

  demoCall_ = button("Demo: beni ara");
  connect(demoCall_, &QPushButton::clicked, this, [this] { if (demo_) demo_->incomingCall("DEMO"); });
  box->addWidget(demoCall_);
  box->addSpacing(6);
  box->addWidget(label("Bağlantı", "muted"));
  auto *row = new QHBoxLayout;
  ports_ = new QComboBox;
  ports_->setObjectName("ports");
  ports_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  ports_->setAccessibleName("Bağlantı noktası");
  refresh_ = button("↻");
  refresh_->setFixedWidth(36);
  refresh_->setStyleSheet("padding: 7px 0;");
  refresh_->setToolTip("Listeyi yenile");
  refresh_->setAccessibleName("Listeyi yenile");
  connect(refresh_, &QPushButton::clicked, this, &MainWindow::refreshPorts);
  row->addWidget(ports_, 1);
  row->addWidget(refresh_);
  box->addLayout(row);
  connect_ = button("Bağlan", "primary");
  connect_->setObjectName("connect");
  connect(connect_, &QPushButton::clicked, this, &MainWindow::toggleConnection);
  box->addWidget(connect_);
  return side;
}

QWidget *MainWindow::buildTopBar() {
  auto *bar = card("topbar");
  auto *row = new QHBoxLayout(bar);
  row->setContentsMargins(18, 10, 18, 10);
  row->setSpacing(8);
  for (QLabel **chip : {&modemChip_, &networkChip_, &signalChip_, &voltageChip_}) row->addWidget(*chip = label());
  modemChip_->setObjectName("modemChip");
  networkChip_->setObjectName("networkChip");
  row->addStretch();
  message_ = label();
  message_->setObjectName("message");
  row->addWidget(message_);
  return bar;
}

QWidget *MainWindow::buildBanners() {
  auto *holder = new QWidget;
  auto *box = new QVBoxLayout(holder);
  box->setContentsMargins(18, 12, 18, 0);
  box->setSpacing(8);

  callBanner_ = card("banner");
  auto *call = new QHBoxLayout(callBanner_);
  callText_ = label();
  callText_->setObjectName("title");
  answer_ = button("Cevapla", "green");
  hangup_ = button("Kapat", "red");
  hangup_->setObjectName("hangup");
  answer_->setObjectName("answer");
  connect(answer_, &QPushButton::clicked, this, [this] { client_.send("answer", true); });
  connect(hangup_, &QPushButton::clicked, this, [this] { client_.send("hangup", true); });
  call->addWidget(callText_, 1);
  call->addWidget(answer_);
  call->addWidget(hangup_);
  box->addWidget(callBanner_);

  pinBanner_ = card("banner");
  auto *pin = new QHBoxLayout(pinBanner_);
  pinText_ = label("SIM kart PIN istiyor. 3 yanlış deneme kartı kilitler.");
  pin_ = new QLineEdit;
  pin_->setObjectName("pin");
  pin_->setEchoMode(QLineEdit::Password);
  pin_->setPlaceholderText("PIN");
  pin_->setMaxLength(8);
  pin_->setFixedWidth(110);
  pin_->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,8}"), pin_));
  pinButton_ = button("PIN'i gir", "primary");
  connect(pinButton_, &QPushButton::clicked, this, &MainWindow::sendPin);
  connect(pin_, &QLineEdit::returnPressed, this, &MainWindow::sendPin);
  pin->addWidget(pinText_, 1);
  pin->addWidget(pin_);
  pin->addWidget(pinButton_);
  box->addWidget(pinBanner_);

  notice_ = card("notice");
  auto *notice = new QHBoxLayout(notice_);
  noticeText_ = label();
  noticeText_->setObjectName("noticeText");
  noticeText_->setWordWrap(true);
  notice->addWidget(noticeText_);
  box->addWidget(notice_);
  return holder;
}

QWidget *MainWindow::buildMessages() {
  auto *page = new QWidget;
  auto *row = new QHBoxLayout(page);
  row->setContentsMargins(18, 12, 18, 18);
  row->setSpacing(12);

  auto *left = card();
  left->setFixedWidth(250);
  auto *leftBox = new QVBoxLayout(left);
  auto *compose = button("Yeni mesaj");
  connect(compose, &QPushButton::clicked, this, [this] {
    showNumber({});
    recipient_->setFocus();
  });
  conversations_ = new QListWidget;
  conversations_->setObjectName("conversations");
  conversations_->setAccessibleName("Sohbetler");
  conversations_->setTextElideMode(Qt::ElideRight);
  conversations_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  connect(conversations_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) { showNumber(item->data(Qt::UserRole).toString()); });
  leftBox->addWidget(compose);
  leftBox->addWidget(conversations_, 1);
  row->addWidget(left);

  auto *right = card();
  auto *box = new QVBoxLayout(right);
  recipient_ = new QLineEdit;
  recipient_->setObjectName("recipient");
  recipient_->setPlaceholderText("Alıcı numarası, örn. 0555 123 45 67");
  connect(recipient_, &QLineEdit::textEdited, this, [this] {
    thread_ = Sms::normalizeNumber(recipient_->text());
    reloadThread();
    updateComposer();
  });
  box->addWidget(recipient_);

  threadArea_ = new QScrollArea;
  threadArea_->setWidgetResizable(true);
  threadArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto *thread = new QWidget;
  thread->setObjectName("thread");
  threadLayout_ = new QVBoxLayout(thread);
  threadLayout_->setContentsMargins(2, 6, 8, 6);
  threadArea_->setWidget(thread);
  // Yeni balonlar yerleşince en alta kay.
  connect(threadArea_->verticalScrollBar(), &QScrollBar::rangeChanged, this,
          [this](int, int max) { threadArea_->verticalScrollBar()->setValue(max); });
  box->addWidget(threadArea_, 1);

  composer_ = new QPlainTextEdit;
  composer_->setObjectName("composer");
  composer_->setPlaceholderText("Mesaj yaz (Enter: gönder, Shift+Enter: yeni satır)");
  composer_->setFixedHeight(76);
  composer_->installEventFilter(this);
  connect(composer_, &QPlainTextEdit::textChanged, this, &MainWindow::updateComposer);
  box->addWidget(composer_);
  auto *bottom = new QHBoxLayout;
  counter_ = label({}, "muted");
  counter_->setObjectName("counter");
  sendButton_ = button("Gönder", "primary");
  sendButton_->setObjectName("send");
  connect(sendButton_, &QPushButton::clicked, this, &MainWindow::sendSms);
  bottom->addWidget(counter_, 1);
  bottom->addWidget(sendButton_);
  box->addLayout(bottom);
  row->addWidget(right, 1);
  return page;
}

QWidget *MainWindow::buildPhone() {
  auto *page = new QWidget;
  auto *row = new QHBoxLayout(page);
  row->setContentsMargins(18, 12, 18, 18);
  row->setSpacing(12);

  auto *pad = card();
  pad->setFixedWidth(300);
  auto *box = new QVBoxLayout(pad);
  dialNumber_ = new QLineEdit;
  dialNumber_->setObjectName("dial");
  dialNumber_->setAlignment(Qt::AlignCenter);
  dialNumber_->setPlaceholderText("Numara");
  connect(dialNumber_, &QLineEdit::returnPressed, this, &MainWindow::dial);
  connect(dialNumber_, &QLineEdit::textChanged, this, &MainWindow::updateUi);
  box->addWidget(dialNumber_);
  auto *grid = new QGridLayout;
  grid->setSpacing(8);
  const QStringList keys{"1", "2", "3", "4", "5", "6", "7", "8", "9", "+", "0", "⌫"};
  for (int i = 0; i < keys.size(); i++) {
    auto *key = button(keys[i], "key");
    key->setFocusPolicy(Qt::NoFocus);
    if (i == 11) {
      key->setAccessibleName("Sil");
      connect(key, &QPushButton::clicked, dialNumber_, &QLineEdit::backspace);
    } else {
      connect(key, &QPushButton::clicked, this, [this, k = keys[i]] { dialNumber_->insert(k); });
    }
    grid->addWidget(key, i / 3, i % 3);
  }
  box->addLayout(grid);
  dialButton_ = button("Ara", "green");
  dialButton_->setObjectName("dialButton");
  dialButton_->setMinimumHeight(42);
  connect(dialButton_, &QPushButton::clicked, this, &MainWindow::dial);
  box->addWidget(dialButton_);
  box->addStretch();
  auto *hint = label("Ses, SIM800L'ye bağlı mikrofon ve hoparlörden gelir; bilgisayardan duyulmaz.", "muted");
  hint->setWordWrap(true);
  box->addWidget(hint);
  row->addWidget(pad);

  auto *right = card();
  auto *rightBox = new QVBoxLayout(right);
  auto *title = label("Son aramalar");
  title->setObjectName("title");
  rightBox->addWidget(title);
  calls_ = new QListWidget;
  calls_->setObjectName("calls");
  calls_->setAccessibleName("Son aramalar");
  connect(calls_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) { dialNumber_->setText(item->data(Qt::UserRole).toString()); });
  rightBox->addWidget(calls_, 1);
  row->addWidget(right, 1);
  return page;
}

QWidget *MainWindow::buildTerminal() {
  auto *page = new QWidget;
  auto *box = new QVBoxLayout(page);
  box->setContentsMargins(18, 12, 18, 18);
  log_ = new QPlainTextEdit;
  log_->setObjectName("log");
  log_->setReadOnly(true);
  log_->setMaximumBlockCount(5000);
  log_->setWordWrapMode(QTextOption::WrapAnywhere);
  box->addWidget(log_, 1);
  auto *row = new QHBoxLayout;
  command_ = new QLineEdit;
  command_->setObjectName("command");
  command_->setPlaceholderText("status | sms <no> <metin> | call <no> | answer | hangup | pin <kod> | at <AT komutu>");
  command_->installEventFilter(this);
  connect(command_, &QLineEdit::returnPressed, this, &MainWindow::runTerminalCommand);
  auto *clear = button("Temizle");
  connect(clear, &QPushButton::clicked, log_, &QPlainTextEdit::clear);
  row->addWidget(command_, 1);
  row->addWidget(clear);
  box->addLayout(row);
  showQuiet_ = new QCheckBox("Arka plandaki otomatik status sorgularını da göster");
  box->addWidget(showQuiet_);
  return page;
}

// ---------------------------------------------------------------- bağlantı

void MainWindow::refreshPorts() {
  QList<QPair<QString, QString>> items;
  int arduino = -1;
  for (const QSerialPortInfo &p : QSerialPortInfo::availablePorts()) {
    if (p.portName().startsWith("tty.")) continue;  // macOS aynı portu cu.* olarak da listeler
    const bool known = QList<quint16>{0x2341, 0x2A03, 0x1A86, 0x0403, 0x10C4}.contains(p.vendorIdentifier());
    if (known && arduino < 0) arduino = items.size();
    items.append({p.portName(), p.systemLocation()});
  }
  items.emplaceBack("Demo", DEMO_PORT);

  bool same = ports_->count() == items.size();
  for (int i = 0; same && i < items.size(); i++) same = ports_->itemData(i).toString() == items[i].second;
  if (same) return;
  const QString selected = ports_->currentData().toString();
  ports_->clear();
  for (const auto &[name, data] : items) ports_->addItem(name, data);
  const int previous = ports_->findData(selected);
  // Tanınan bir kart yoksa demo seçili gelir; demo seçiliyken Arduino takılırsa ona geç.
  if (arduino >= 0 && (previous < 0 || selected == DEMO_PORT)) ports_->setCurrentIndex(arduino);
  else ports_->setCurrentIndex(previous >= 0 ? previous : int(items.size()) - 1);
}

void MainWindow::toggleConnection() {
  if (client_.isOpen()) { client_.close(); return; }
  if (ports_->currentData() == DEMO_PORT) startDemo(new DemoDevice);
  else connectTo(ports_->currentData().toString());
}

void MainWindow::connectTo(const QString &port) {
  QString error;
  if (!client_.openSerial(port, &error)) {
    notify("Port açılamadı: " + error, true);
    return;
  }
  ports_->setCurrentIndex(ports_->findData(port));
  appendLog("Bağlandı: " + port, "info");
  updateUi();
}

void MainWindow::startDemo(DemoDevice *device) {
  demo_ = device;
  ports_->setCurrentIndex(ports_->findData(DEMO_PORT));
  client_.open(device);
  appendLog("Demo modu: gerçek SMS veya arama yapılmaz, ama yapılanlar geçmişe yazılır", "info");
  updateUi();
}

void MainWindow::onClosed(const QString &reason) {
  statusTimer_.stop();
  if (!call_.state.isEmpty()) onCall("ended", {}, "disconnected");
  modem_.clear();
  network_.clear();
  operator_.clear();
  signal_ = voltage_ = 0;
  denied_ = false;
  appendLog(reason.isEmpty() ? QString("Bağlantı kapatıldı") : reason, "info");
  if (!reason.isEmpty()) notify(reason, true);
  updateUi();
}

void MainWindow::checkHistory() {
  if (history_.error().isEmpty()) return;
  notify(history_.error(), true);
  appendLog(history_.error(), "error");
}

// ---------------------------------------------------------------- cihazdan gelenler

void MainWindow::onEvent(const QJsonObject &e) {
  const QString name = e["event"].toString(), state = e["state"].toString();
  if (name == "boot") {
    modem_.clear();
    network_.clear();
    if (!call_.state.isEmpty()) onCall("ended", {}, "disconnected");
    client_.send("status", false, true);
    statusTimer_.start();
  } else if (name == "modem") {
    if (state == "restarted") notify("Modül kendi kendine resetlendi, beslemeyi kontrol et", true);
    else modem_ = state;
    if (state != "ready") network_.clear();
    if (state == "ready") client_.send("status", false, true);
  } else if (name == "network") {
    network_ = state;
    if (state == "denied") denied_ = true;
    if (registered(state)) {
      denied_ = false;
      client_.send("status", false, true);
    }
  } else if (name == "power") {
    notify("Besleme uyarısı: " + e["message"].toString(), true);
  } else if (name == "call") {
    onCall(state, e["number"].toString(), e["reason"].toString());
  } else if (name == "sms") {
    const QString from = Sms::normalizeNumber(e["from"].toString());
    QDateTime time = QDateTime::fromString(e["time"].toString(), Qt::ISODate).toLocalTime();
    if (!time.isValid()) time = QDateTime::currentDateTime();
    QString text = e["text"].toString();
    if (e["truncated"].toBool()) text += " […eksik geldi]";
    history_.addMessage(from, text, time, History::Received);
    const bool visible = isActiveWindow() && pages_->currentIndex() == 0 && thread_ == from;
    if (!visible) {
      unread_[from]++;
      notify("Yeni mesaj: " + displayNumber(from), false);
      QApplication::alert(this);
    }
    checkHistory();
    if (thread_ == from) reloadThread();
    reloadConversations();
  }
  updateUi();
}

void MainWindow::onStatus(const QJsonObject &s) {
  modem_ = s["modem"].toString();
  network_ = s["network"].toString();
  if (network_ == "denied") denied_ = true;
  if (registered(network_)) denied_ = false;
  operator_ = s["operator"].toString();
  signal_ = s["signal_dbm"].toInt();
  voltage_ = s["voltage_mv"].toInt();
  // Olay kaçmışsa arama durumunu eşitle.
  const QString call = s["call"].toString();
  if (call == "idle" && !call_.state.isEmpty()) onCall("ended", {}, "normal");
  else if (call != "idle" && !call.isEmpty() && call_.state.isEmpty()) onCall(call, {}, {});
  if (!statusTimer_.isActive()) statusTimer_.start();
}

void MainWindow::onFinished(int id, const QJsonObject &r) {
  const bool ok = r["ok"].toBool();
  const QString cmd = r["cmd"].toString(), error = r["error"].toString();
  if (cmd == "status" && ok) onStatus(r);

  if (pendingSms_.contains(id)) {
    const qint64 message = pendingSms_.take(id);
    const QString text = pendingText_.take(id);
    // Bu hatalarda mesaj şebekeye verilmiş olabilir; "gitmedi" demek ikinci kez göndertir.
    const bool unknown = QStringList{"timeout", "no_response", "device_reset", "disconnected"}.contains(error);
    history_.setStatus(message, ok ? History::Sent : unknown ? History::Unknown : History::Failed);
    if (!ok && !unknown && composer_->toPlainText().isEmpty()) composer_->setPlainText(text);
    reloadThread();
    reloadConversations();
  }
  if (id == pinId_) {
    pinId_ = 0;
    if (ok) pinText_->setText("PIN kabul edildi.");
    else pinText_->setText(errorText(r) + ". Tekrar denemeden önce PIN'den emin ol, 3 yanlış kartı kilitler.");
  }
  if (!ok && cmd != "status" && client_.isOpen()) {
    QString text = errorText(r);
    if ((cmd == "sms" || cmd == "call") && !registered(network_)) text += ", şebekeye bağlı değil";
    notify(text, true);
  }
  updateUi();
}

void MainWindow::onCall(const QString &state, const QString &number, const QString &reason) {
  if (state == "ended") {
    if (call_.state.isEmpty()) return;
    const QDateTime now = QDateTime::currentDateTime();
    history_.addCall({call_.number.isEmpty() ? number : call_.number, call_.started, call_.outgoing,
                      call_.answered.isValid() ? int(call_.answered.secsTo(now)) : -1, reason});
    call_ = {};
    callTimer_.stop();
    reloadCalls();
    notify(reason == "busy" ? "Hat meşgul" : reason == "no_answer" ? "Cevap yok" : "Arama bitti", false);
    checkHistory();
    return;
  }
  if (call_.state.isEmpty()) {
    call_.started = QDateTime::currentDateTime();
    call_.outgoing = state != "incoming";
    callTimer_.start();
    if (state == "incoming") QApplication::alert(this);
  }
  call_.state = state;
  if (!number.isEmpty()) call_.number = Sms::normalizeNumber(number);
  if (state == "active" && !call_.answered.isValid()) call_.answered = QDateTime::currentDateTime();
}

void MainWindow::updateUi() {
  const bool open = client_.isOpen(), ready = modem_ == "ready", inCall = !call_.state.isEmpty();
  connect_->setText(open ? "Bağlantıyı kes" : "Bağlan");
  ports_->setEnabled(!open);
  refresh_->setEnabled(!open);
  demoCall_->setVisible(open && demo_);
  demoCall_->setEnabled(ready && !inCall);

  if (!open) setChip(modemChip_, "Bağlı değil", "off");
  else if (modem_.isEmpty()) setChip(modemChip_, "Arduino bekleniyor", "warn");
  else setChip(modemChip_, modemText(modem_), ready ? "ok" : modem_ == "starting" || modem_ == "sim_pin_required" ? "warn" : "bad");
  const QString network = network_.isEmpty() || !open ? QString()
                        : registered(network_) && !operator_.isEmpty() ? operator_ : networkText(network_);
  setChip(networkChip_, network, registered(network_) ? "ok" : network_ == "denied" ? "bad" : "warn");
  setChip(signalChip_, signal_ ? QString("Sinyal %1 dBm").arg(signal_) : QString(),
          signal_ >= -90 ? "ok" : signal_ >= -104 ? "warn" : "bad");
  setChip(voltageChip_, voltage_ ? QString("%1 V").arg(voltage_ / 1000.0, 0, 'f', 2) : QString(),
          voltage_ >= 3700 && voltage_ <= 4400 ? "ok" : voltage_ >= 3500 && voltage_ <= 4400 ? "warn" : "bad");

  callBanner_->setVisible(inCall);
  if (inCall) {
    QString text = callText(call_.state) + ": " + displayNumber(call_.number);
    if (call_.answered.isValid()) text += "   " + duration(call_.answered.secsTo(QDateTime::currentDateTime()));
    callText_->setText(text);
    answer_->setVisible(call_.state == "incoming");
    hangup_->setText(call_.state == "incoming" ? "Reddet" : "Kapat");
  }

  const bool pinNeeded = modem_ == "sim_pin_required";
  if (!pinNeeded && pinBanner_->isVisibleTo(this) && !pinId_)
    pinText_->setText("SIM kart PIN istiyor. 3 yanlış deneme kartı kilitler.");
  pinBanner_->setVisible(pinNeeded);
  pin_->setEnabled(!pinId_);
  pinButton_->setEnabled(!pinId_);

  QString notice;
  if (modem_ == "offline") notice = "SIM800L cevap vermiyor. Beslemeyi (yaklaşık 4 V), GND'yi ve TXD/RXD kablolarını kontrol et.";
  else if (modem_ == "sim_error") notice = "SIM kart okunamıyor. Kartın takılı ve doğru yönde olduğundan emin ol.";
  else if (modem_ == "sim_puk_required") notice = "SIM kart kilitlendi. Kartı telefona takıp PUK koduyla aç.";
  else if (ready && denied_ && !registered(network_))
    notice = "Şebeke, modülün kaydını reddetti. Olası nedenler: IMEI'nin kayıtsız/kapalı olması ya da hattın 2G'de "
             "çalışmaması. Kayıt olmadan SMS ve arama çalışmaz.";
  noticeText_->setText(notice);
  notice_->setVisible(!notice.isEmpty());
  callBanner_->parentWidget()->setVisible(inCall || pinNeeded || !notice.isEmpty());

  dialButton_->setEnabled(ready && !inCall && Sms::isValidNumber(Sms::normalizeNumber(dialNumber_->text())));
  updateComposer();
}

void MainWindow::notify(const QString &text, bool error) {
  message_->setText(text);
  message_->setProperty("role", error ? "error" : "muted");
  message_->style()->unpolish(message_);
  message_->style()->polish(message_);
  messageTimer_.start(8000);
}

// ---------------------------------------------------------------- kullanıcı işlemleri

void MainWindow::sendPin() {
  if (pinId_ || modem_ != "sim_pin_required") return;
  if (pin_->text().size() < 4) { pinText_->setText("PIN 4-8 rakam olmalı."); return; }
  pinId_ = client_.send("pin " + pin_->text());
  pin_->clear();
  pinText_->setText("PIN deneniyor…");
  updateUi();
}

void MainWindow::sendSms() {
  if (!sendButton_->isEnabled()) return;
  const QString text = composer_->toPlainText();
  const qint64 message = history_.addMessage(thread_, text, QDateTime::currentDateTime(), History::Sending);
  checkHistory();
  const int id = client_.send(Sms::command(thread_, text));
  pendingSms_[id] = message;
  pendingText_[id] = text;
  composer_->clear();
  reloadThread();
  reloadConversations();
}

void MainWindow::dial() {
  if (dialButton_->isEnabled()) client_.send("call " + Sms::normalizeNumber(dialNumber_->text()));
}

void MainWindow::updateComposer() {
  const QString text = composer_->toPlainText();
  const Sms::Size size = Sms::measure(text);
  const bool tooLong = size.used > size.limit;
  counter_->setText(QString("%1 / %2%3").arg(size.used).arg(size.limit)
                      .arg(tooLong ? "  Mesaj tek SMS'e sığmıyor" : size.limit == 70 ? "  Türkçe karakter veya emoji var" : ""));
  counter_->setProperty("role", tooLong ? "error" : "muted");
  counter_->style()->unpolish(counter_);
  counter_->style()->polish(counter_);
  sendButton_->setEnabled(modem_ == "ready" && !tooLong && !text.trimmed().isEmpty() && Sms::isValidNumber(thread_));
}

void MainWindow::showNumber(const QString &number) {
  thread_ = number;
  recipient_->setText(number);
  unread_.remove(number);
  reloadThread();
  reloadConversations();
  updateComposer();
}

void MainWindow::reloadConversations() {
  conversations_->clear();
  for (const History::Message &m : history_.conversations()) {
    const int unread = unread_.value(m.number);
    auto *item = new QListWidgetItem(QString("%1%2\n%3").arg(displayNumber(m.number),
                                       unread ? QString("  (%1 yeni)").arg(unread) : QString(),
                                       (m.status == History::Received ? "" : "Sen: ") + m.text.simplified()));
    item->setData(Qt::UserRole, m.number);
    QFont font = item->font();
    font.setBold(unread);
    item->setFont(font);
    conversations_->addItem(item);
    if (m.number == thread_) conversations_->setCurrentItem(item);
  }
}

void MainWindow::reloadThread() {
  while (QLayoutItem *item = threadLayout_->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  threadLayout_->addStretch();
  const auto messages = thread_.isEmpty() ? QList<History::Message>() : history_.messages(thread_);
  if (messages.isEmpty()) {
    auto *empty = label(thread_.isEmpty() ? "Bir sohbet seç ya da alıcı numarası yaz." : "Bu numarayla mesaj yok.", "muted");
    empty->setAlignment(Qt::AlignCenter);
    threadLayout_->addWidget(empty);
    threadLayout_->addStretch();
    return;
  }
  for (const History::Message &m : messages) {
    const bool out = m.status != History::Received;
    const Qt::Alignment side = out ? Qt::AlignRight : Qt::AlignLeft;
    auto *bubble = label(m.text);
    bubble->setProperty("bubble", out ? "out" : "in");
    bubble->setWordWrap(true);
    bubble->setTextInteractionFlags(Qt::TextSelectableByMouse);
    threadLayout_->addWidget(bubble, 0, side);
    bubble->ensurePolished();  // yazı tipi ancak pencereye eklendikten sonra belli olur, ölçüm ondan sonra
    const QRect text = bubble->fontMetrics().boundingRect(QRect(0, 0, 380, 10000), Qt::TextWordWrap, m.text);
    bubble->setFixedWidth(qMin(text.width() + 30, 410));
    bubble->setFixedHeight(bubble->heightForWidth(bubble->width()));
    QString info = shortTime(m.time);
    if (m.status == History::Sending) info += " · gönderiliyor";
    if (m.status == History::Sent) info += " · gönderildi";
    if (m.status == History::Failed) info += " · gönderilemedi";
    if (m.status == History::Unknown) info += " · sonucu belirsiz, gitmiş olabilir";
    threadLayout_->addWidget(label(info, m.status == History::Failed || m.status == History::Unknown ? "error" : "muted"), 0, side);
  }
}

void MainWindow::reloadCalls() {
  calls_->clear();
  for (const History::Call &c : history_.calls()) {
    const QString result = c.seconds >= 0 ? duration(c.seconds) : c.reason == "busy" ? "meşgul"
                         : c.outgoing ? "cevaplanmadı" : "cevapsız";
    auto *item = new QListWidgetItem(QString("%1  %2\n%3 · %4 · %5").arg(c.outgoing ? "↗" : "↙", displayNumber(c.number),
                                       c.outgoing ? "Giden" : "Gelen", shortTime(c.time), result));
    item->setData(Qt::UserRole, c.number);
    calls_->addItem(item);
  }
}

// ---------------------------------------------------------------- terminal

void MainWindow::appendLog(const QString &text, const QString &kind) {
  const bool dark = Theme::isDark();
  QTextCharFormat format;
  format.setForeground(QColor(kind == "sent" ? (dark ? "#a9c1ff" : "#1f4fd1") : kind == "error" ? (dark ? "#ff9d9d" : "#b02525")
                            : kind == "ok" ? (dark ? "#6fdc9f" : "#12683b") : kind == "info" ? (dark ? "#9aa2b4" : "#5d6473")
                            : (dark ? "#e8ebf2" : "#1a1d24")));
  QScrollBar *bar = log_->verticalScrollBar();
  const bool atEnd = bar->value() == bar->maximum();
  QTextCursor cursor(log_->document());
  cursor.movePosition(QTextCursor::End);
  if (!log_->document()->isEmpty()) cursor.insertBlock();
  cursor.insertText(QTime::currentTime().toString("HH:mm:ss  ") + text, format);
  if (atEnd) bar->setValue(bar->maximum());
}

void MainWindow::runTerminalCommand() {
  const QString line = command_->text().trimmed();
  if (line.isEmpty()) return;
  if (!client_.isOpen()) { appendLog("Önce Bağlan'a bas", "info"); return; }
  if (!line.startsWith("pin", Qt::CaseInsensitive) && !line.contains("CPIN", Qt::CaseInsensitive)) commandHistory_.append(line);
  commandIndex_ = commandHistory_.size();
  command_->clear();
  client_.send(line);
}

bool MainWindow::eventFilter(QObject *object, QEvent *event) {
  if (event->type() == QEvent::KeyPress) {
    const auto *key = static_cast<QKeyEvent *>(event);
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    if (object == composer_ && enter && !(key->modifiers() & Qt::ShiftModifier)) {
      sendSms();
      return true;
    }
    if (object == command_ && (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
      commandIndex_ = qBound(0, commandIndex_ + (key->key() == Qt::Key_Up ? -1 : 1), int(commandHistory_.size()));
      command_->setText(commandHistory_.value(commandIndex_));
      return true;
    }
  }
  return QMainWindow::eventFilter(object, event);
}

void MainWindow::changeEvent(QEvent *event) {
  // Sistem açık/koyu temaya geçince renkleri yenile (setStyleSheet aynı olayı tekrar üretir).
  if (event->type() == QEvent::PaletteChange && !styling_) {
    const QString css = Theme::styleSheet();
    if (css != styleSheet()) {
      styling_ = true;
      setStyleSheet(css);
      styling_ = false;
    }
  }
  QMainWindow::changeEvent(event);
}
