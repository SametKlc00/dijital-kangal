# Dijital Kangal - Akıllı Ahır Takip ve Kontrol Sistemi

Dijital Kangal, ESP32 tabanlı bir akıllı ahır izleme ve kontrol sistemidir. Sistem; sıcaklık, nem, metan gazı, ses hareketliliği, ışık seviyesi ve su seviyesini sensörlerle takip eder. Fanlar ve LED aydınlatma web tabanlı dashboard üzerinden manuel veya otomatik olarak kontrol edilebilir.

## Özellikler

- ESP32 tabanlı Wi-Fi bağlantısı
- Web tabanlı dashboard
- Sıcaklık ve nem takibi
- Metan gazı takibi
- Ses hareketliliği algılama
- Su seviyesi uyarısı
- LDR ile ortam ışığı kontrolü
- Fan 1, Fan 2 ve LED kontrolü
- Otomatik / manuel mod
- Ahır sağlık skoru
- 2D ahır krokisi
- Akıllı bakım sayaçları
- Uyarı geçmişi
- CSV veri dışa aktarma

## Kullanılan Bileşenler

- ESP32
- 2x DHT22 sıcaklık/nem sensörü
- 2x MQ-4 metan gaz sensörü
- 2x KY-037 ses sensörü
- LDR ışık sensörü
- Su seviye sensörü
- 4 kanallı röle modülü
- 2x 12V fan
- 12V LED aydınlatma

## Haberleşme

Sistem Wi-Fi üzerinden HTTP protokolü ile çalışır. ESP32 kendi web sunucusunu oluşturur ve dashboard üzerinden sensör verilerini JSON formatında gönderir.

## Not

Bu proje bir prototiptir. Gerçek ahır kullanımında endüstriyel sensörler, koruma devreleri, sigorta ve uygun muhafaza kullanılması önerilir.