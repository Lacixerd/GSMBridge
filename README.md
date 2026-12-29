# GSMBridge

Arduino Uno + SIM800L ile SMS ve telefon araması. Arduino, bilgisayardan satır satır komut alır ve her satırda bir JSON nesnesi döndürür. Terminal ve Qt arayüzü aynı protokolü kullanır.

## Bağlantı

| Arduino | SIM800L |
|---|---|
| D3 (RX) | TXD |
| D2 (TX) | RXD (gerilim bölücü üzerinden) |
| GND | GND (step-down çıkışı ile ortak) |

## Çalıştırma

```sh
pio run -t upload        # yükle
pio device monitor       # terminal (9600 baud, UTF-8)
pio test -e native       # donanımsız testler
```

## Masaüstü arayüzü (Qt 6, C++)

```sh
brew install qtbase qtserialport cmake    # bir kez
./desktop/run.sh                          # derle ve aç
./desktop/run.sh --demo                   # donanımsız demo
./desktop/run.sh --port /dev/cu.usbserial-110
```

- Mesajlar, Telefon ve Terminal sayfaları vardır. SIM PIN isterse pencerede sorulur; PIN kaydedilmez, kayıtlarda `****` görünür.
- `run.sh` ile açılan kabuk da aynı bağlantıyı kullanır: aşağıdaki komutları oraya yazabilirsin, cevaplar orada da görünür.
- Seri portu aynı anda tek program kullanmalı. Arayüz bağlıyken `pio device monitor` açma; `pio run -t upload` öncesinde de bağlantıyı kes.
- Mesaj ve arama geçmişi şifresiz bir JSON dosyasında saklanır (`desktop/data/history.json`). Dosyayı yalnızca arayüz kapalıyken düzenle. Gerçek SMS'lerin olacağı için git'e eklenmez. Projeyi başka klasöre taşırsan `desktop/build` klasörünü sil.
- Demoda yapılanlar da aynı dosyaya yazılır. Dosyayı silersen geçmiş boş başlar.
- Demo, Arduino kodunun aynısını taklit bir modemle çalıştırır. Sonu 9 olan numaralar meşgul çalar.
- Tema sistemi izler; `GSMBRIDGE_THEME=dark` veya `light` ile sabitlenebilir.

Testler: `cmake --build desktop/build && QT_QPA_PLATFORM=offscreen desktop/build/desktop_test`

## Komutlar

| Komut | Açıklama |
|---|---|
| `status` | Modem, şebeke, operatör, sinyal, besleme gerilimi, arama durumu |
| `sms +905551234567 Merhaba` | SMS gönder. Metinde `\n` satır sonu, `\\` ters bölüdür |
| `call +905551234567` | Ara |
| `answer` / `hangup` | Gelen aramayı aç / aramayı kapat ya da reddet |
| `pin 1234` | SIM PIN'i gir (yalnızca `sim_pin_required` durumunda) |
| `at AT+CSQ` | Modüle ham AT komutu gönder (hata ayıklama) |
| `help` | Komut listesi |

SMS sınırı 160 karakterdir. Türkçe'ye özgü karakter, emoji ya da `` ` ^ { } [ ] ~ \ | `` varsa 70'e düşer. Uzun mesaj bölünmez, `text_too_long` döner.

## Protokol (sürüm 1)

- 9600 8N1, UTF-8. Komut satırı `\n` veya `\r\n` ile biter, en fazla 255 bayttır.
- Yeni komut göndermeden önce öncekinin `response` satırı beklenmelidir; yoksa `busy` döner.
- `event` satırları her an, komutla cevabı arasında da gelebilir.
- Seri port açılınca Uno resetlenir. Arayüz `modem: ready` olayını beklemelidir.
- `call` komutunun `ok:true` cevabı yalnızca aramanın başladığını söyler; sonuç `call` olaylarından izlenir.

```json
{"type":"response","cmd":"sms","ok":true,"ref":42}
{"type":"response","cmd":"sms","ok":false,"error":"cms_error","code":500}
{"type":"event","event":"sms","from":"+905551234567","time":"2026-12-25T20:14:00+03:00","text":"Merhaba"}
{"type":"event","event":"call","state":"incoming","number":"+905551234567"}
{"type":"event","event":"call","state":"ended","number":"+905551234567","reason":"busy"}
```

| Olay | Alanlar |
|---|---|
| `boot` | `protocol` |
| `modem` | `state`: `offline` `starting` `sim_pin_required` `sim_puk_required` `sim_error` `ready` `restarted` |
| `network` | `state`: `not_registered` `registered` `searching` `denied` `roaming` `unknown` |
| `call` | `state`: `dialing` `ringing` `active` `held` `incoming` `ended`; `number`; bittiyse `reason`: `normal` `busy` `no_answer` `no_dialtone` |
| `sms` | `from`, `time`, `text`; metin yarım kaldıysa `truncated` |
| `power` | `message`: modülün gerilim uyarısı |
| `raw` | `line`: `at` komutunun çıktısı |

Hatalar: `busy` `unknown_command` `line_too_long` `not_ready` `timeout` `modem_error` `cme_error` `cms_error` `call_failed` `call_in_progress` `no_incoming_call` `bad_number` `bad_pin` `text_empty` `text_too_long`. `busy`, `unknown_command` ve `line_too_long` cevaplarında `cmd` alanı yoktur.

`sms` için `timeout`, mesajın kesin gitmediği anlamına gelmez; otomatik tekrar aynı mesajı iki kez gönderebilir.

## Bilinen sınırlar

- Gelen SMS SIM'e kaydedilmez. O anda bilgisayar bağlı değilse mesaj kaybolur.
- Çok parçalı uzun SMS'ler ayrı `sms` olayları olarak gelir.
- Görüşme sürerken gelen ikinci arama bildirilmez.

## Kod yapısı

- `src/main.cpp`: pinler ve seri portlar
- `lib/GsmBridge/Sim800.*`: AT komutları ve modem durumu, arayüzden habersiz
- `lib/GsmBridge/Protocol.*`: komut okuma ve JSON yazma
- `test/`: sahte SIM800L ile testler
- `desktop/src/BridgeClient.*`: seri port, komut sırası ve JSON okuma; pencereden habersiz
- `desktop/src/MainWindow.*`: arayüz
- `desktop/src/History.*`: mesaj ve arama geçmişi
- `desktop/src/DemoDevice.*`: donanımsız demo
