#include "DemoDevice.h"
#include "MainWindow.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QSocketNotifier>
#include <cstdio>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

// Uygulamayı açan terminal de aynı bağlantıyı kullanır: yazılan her satır komut olarak gider,
// cihazın bütün cevapları oraya da yazılır.
static void attachShell(BridgeClient &client, QObject *parent) {
  const auto print = [](const QString &line, bool quiet) {
    if (quiet) return;
    fprintf(stdout, "%s\n", line.toUtf8().constData());
    fflush(stdout);
  };
  QObject::connect(&client, &BridgeClient::lineReceived, parent, print);
  QObject::connect(&client, &BridgeClient::closed, parent, [](const QString &reason) {
    fprintf(stderr, "Bağlantı kapandı %s\n", reason.toUtf8().constData());
  });
#ifdef Q_OS_UNIX
  // Arka planda (&) çalışırken terminalden okumak süreci durdurur.
  if (isatty(STDIN_FILENO) && tcgetpgrp(STDIN_FILENO) != getpgrp()) return;
  auto *input = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, parent);
  QObject::connect(input, &QSocketNotifier::activated, parent, [&client, input, buffer = QByteArray()]() mutable {
    char chunk[1024];
    const ssize_t n = read(STDIN_FILENO, chunk, sizeof chunk);
    if (n <= 0) { input->setEnabled(false); return; }
    buffer.append(chunk, n);
    for (qsizetype end; (end = buffer.indexOf('\n')) >= 0; buffer.remove(0, end + 1)) {
      const QString line = QString::fromUtf8(buffer.left(end)).trimmed();
      if (line.isEmpty()) continue;
      if (client.isOpen()) client.send(line);
      else fprintf(stderr, "Bağlı değil: pencereden Bağlan'a bas ya da --port ile başlat\n");
    }
  });
#endif
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName("GSMBridge");
  QApplication::setStyle("Fusion");

  QCommandLineParser args;
  args.setApplicationDescription("SIM800L ile SMS ve arama. Bu terminale yazılan komutlar da cihaza gider.");
  args.addHelpOption();
  const QCommandLineOption port("port", "Açılışta bağlanılacak seri port.", "port");
  const QCommandLineOption demo("demo", "Donanımsız demo modunda başla.");
  args.addOptions({port, demo});
  args.process(app);

  MainWindow window(QStringLiteral(HISTORY_FILE));
  attachShell(window.client(), &window);
  window.show();
  if (args.isSet(demo)) window.startDemo(new DemoDevice);
  else if (args.isSet(port)) window.connectTo(args.value(port));
  return app.exec();
}
