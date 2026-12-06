# GeekMagic SmallTV-Ultra — реверс-инжиниринг прошивки и триаж «базы»

**Дата:** 2026-08-10
**Объект:** `E:/z/Home/dev/gm_for_mp` (образы Ultra-V9.0.24 … V9.0.50)
**Цель:** определить, что является «базой» прошивки (железо, дисплей, WiFi, файловая система, Web Console с OTA), а что можно вырезать без потери работоспособности устройства.

---

## 0. TL;DR

| Вопрос | Ответ |
|---|---|
| Чип | **ESP8266EX** (модуль ESP-12F / клон CS-12F-N4). Не ESP32. |
| Дисплей | 1.5" IPS **240×240**, контроллер **ST7789V**, SPI, RGB565 |
| Тачскрин | **Отсутствует физически.** Никакого touch-контроллера на плате нет |
| Формат `.bin` | Стандартный **ESP8266 app-image** (magic `0xE9`, 2 сегмента), НЕ merged-flash |
| Ошибка «Magic Byte» из README | Враньё в README: файл **валидный**. Реальная причина — **антивирус портит скачанный .bin** |
| Flash-размер | **4 MB**, partition ≈ `4m1m` (app ~1 MB ×2 + LittleFS ~2 MB) |
| Прошивка закрытая | Официальный репо = **только бинарники**, исходников нет (issue #40 открыт годами) |
| «База» | WiFi (STA+AP) · HTTP-сервер + авторизация · LittleFS · ST7789-драйвер · JPEG/GIF-декодер · OTA `/update` |
| Можно резать | Погода (3 API) · темы/автопереключение · GIF-плеер · NTP/timezone/DST · night-mode · stock/crypto |
| Домашняя интеграция | В стоке **отсутствует** — HA делается внешним клиентом (`geekmagic-hacs`), удалять нечего |
| Ключевой вывод | Резать сток **не нужно и нельзя** (нет исходников). Правильный путь — **написать свою минимальную прошивку**; все пины, эндпоинты и ограничения уже известны |

---

## 1. Аппаратная часть

### 1.1 Чип и память

Подтверждено тремя независимыми источниками:

1. **Строка в самом образе** (`FW-Smalltv-Ultra-V9.0.50.bin`, offset `0x07ad55`):
   ```
   This Firmware ONLY supports ESP8266!!!
   Check your Device Model !!!
   ```
2. **Строки SDK в прошивке**: `esp_wifi_set_channel`, `nvs_flash_init`, `Flash size download`, `Deep-Sleep Wake`, `Hardware Watchdog`, `Software/System restart`, `External System`, `Power On` — это ROM-строки загрузчика ESP8266.
3. **Сообщество** (ESPHome device page, u1pns/smalltv-ultra, yaniv-golan skill):

| Параметр | Значение |
|---|---|
| MCU | ESP8266EX @ 80 MHz (возможно 160) |
| Модуль | ESP-12F / CS-12F-N4 |
| RAM | 80 KB heap, **PSRAM нет** |
| Flash | 4 MB |
| Wi-Fi | 802.11 b/g/n, **только 2.4 GHz** |
| Bluetooth / звук / датчики / кнопки | **нет** |
| Питание | USB-C 5 V ≥1 A (только power, data нет) |
| Размер корпуса | 35 × 39 × 45 мм |

Критично для «базы»: **полный кадр 240×240×2 = 115 KB не помещается в RAM** → отрисовка обязательна попиксельно/построчно. Это архитектурное ограничение, а не выбор стока.

### 1.2 Дисплей и распиновка

Консенсус трёх источников (ESPHome config, TFT_eSPI build flags в glancebox, Arduino_GFX в Times-Z):

| Функция | GPIO | Комментарий |
|---|---|---|
| SPI CLK | **14** (HSPI) | hardware SPI |
| SPI MOSI | **13** (HSPI) | |
| DC (data/command) | **0** | ⚠️ bootstrap-пин ESP8266 |
| RST | **2** | ⚠️ bootstrap-пин |
| CS | **—** (подтянут аппаратно) | `TFT_CS=-1` |
| Backlight (PWM) | **5** | `inverted: true`, 200 Hz–1 kHz |

```yaml
display:
  platform: mipi_spi      # или TFT_eSPI: -DST7789_DRIVER=1
  model: ST7789V
  dimensions: {width: 240, height: 240}
  color_depth: 8          # ESPHome: 8-bit; Arduino: RGB565
  invert_colors: true     # ОБЯЗАТЕЛЬНО, иначе цвета инвертированы
  spi_mode: mode3
  SPI_FREQUENCY: 40000000
```

### 1.3 Тачскрина нет

Это важный факт для постановки задачи. Доказательства:

- Все community-прошивки ставят `-DTOUCH_CS=-1` (bvweerd) или просто не объявляют touch.
- yaniv-golan device-reference прямо: **«Touch input (no touchscreen)»** — в списке «чего нет».
- В строках стоковой прошивки **нет ни одного** упоминания тач-контроллера (`CST816S`, `FT6336`, `XPT2046`, `GT911`, `touch`, `TP_`), хотя там есть строки уровня `lfs_mlist_isopen`, `uclose`, `Connection`.
- Управление устройством — только через **веб-консоль** (вручную) и через HTTP API. «Свайпы» в описаниях — это UI веб-страницы, а не экран.

> Если в исходной постановке задачи «тач» числился частью базы — его нужно исключить. Драйвер писать не для чего.

---

## 2. Формат бинарника и разбор «Magic Byte»

### 2.1 Заголовки всех образов идентичны

| Файл | Размер | magic | segs | entry | flash cfg | поле размера | MD5 |
|---|---|---|---|---|---|---|---|
| v24.bin (V9.0.24) | 503 472 | `0xE9` | 2 | `0x4010f480` | `0xF0` | `0xD60` | `4f958b04659bdb0bce6fa7d2cfd6b825` |
| FW-…-V9.0.40.bin | 510 496 | `0xE9` | 2 | `0x4010f480` | `0xF0` | `0xD60` | `2cb55f1baec41e6bc4b043bb8d6f1103` |
| FW-…-V9.0.46.bin | 501 040 | `0xE9` | 2 | `0x4010f480` | `0xF0` | `0xD60` | `fc5ff82fb0a5ce23fc6e4b1beec622d9` |
| FW-…-V9.0.50.bin | 505 200 | `0xE9` | 2 | `0x4010f480` | `0xF0` | `0xD60` | `a5fe50093ada3c2637225bbf306a62c3` |
| v31.bin (V9.0.31) | 509 792 | `0xE9` | 2 | `0x4010f480` | `0xF0` | `0xD60` | `b18f1a2abf43f6a24c5a6a4289789b7e` |

Проверка сырых байтов:
```
d[0]=0xe9  d[1]=0x02 (2 сегмента)  d[4:8]=0x4010f480 (entry, IRAM)
d[9]=0xf0  (flash dummy: size=0 → 512KB, mode bits=15)
d[12:16]=0x00000d60 → 0xd60*4 = 0x3580 = 13696 байт текста (сегмент 0)
seg0 load=0x40004b1c len=0x3580        ✔ корректно
seg1 load=0x3fffdfc0 len=0x7850        ✔ DRAM/heap-сегмент
```

### 2.2 Почему esptool падает

`esptool.py image-info` выдаёт:
```
Segment 0: load address 0x40004B1C, file size 1073684664
A fatal error occurred: Segment 0 read size exceeded the filesize
```

Причина: **это app-image, а не merged-flash**. Он рассчитан на запись в `0x40000` (смещение IROM-апликации в 4MB-карте), а не в `0x0`. Когда esptool читает его как full-flash с `0x0`, он попадает в середину другого контента и парсит мусор.

Попытка `--flash_size 4MB` тоже неудачна: заголовок несёт `flash_size=0x00` (512 KB) — типично для Arduino/PlatformIO-артефакта, где реальная конфигурация флеша приходит из bootloader (`eagle.flash.4m1m.ld`).

**Вывод: файлы целостны и корректны.**

### 2.3 Настоящая причина «Magic Byte»

README.md содержит ложную инструкцию: *«please use merge bin files in zip folder to update»* — **в архивах слитых (merged) файлов нет**, только app-image. Плюс сам текст противоречив («use merge bin files», потом «re-download firmware file»).

Реальные причины ошибки, подтверждённые:

1. **Антивирус.** Прямая цитата из `Please read me before update !!!.txt`:
   > *«if you are using 360 antivirus or other similar software, please turn it off or quite it. It will destroy your bin file.»*
   Антивирус (360 и аналоги) модифицирует/блокирует скачанный `.bin` → первый байт перестаёт быть `0xE9`.
2. **Не та модель.** Устройство проверяет и печатает `This Firmware ONLY supports ESP8266!!!` — PRO (ESP32) и Ultra несовместимы.
3. **Не то смещение при UART-прошивке** → `Chunked SHA fail, continue...` (эта строка тоже есть в образе).

Сама проверка живёт в Arduino-cores `Updater.cpp` — строки найдены в образе блоком:
```
0x071fdd Magic byte is not 0xE9
0x071ff8 new Flash config wrong, real size:
         MD5 verification failed:
         Stream Read Timeout / Bad Size Given / Not Enough Space / Flash Read Failed
```
То есть **сток использует стандартный Arduino `Update` класс**: magic-byte → размер → MD5 → write → `end(true)`.

### 2.4 Ограничение размера OTA

Из `u1pns/smalltv-ultra/docs/01-jailbreak.md`:
> *«The factory firmware only accepts images that fit in the space it reserves for an update.»*

Практический лимит, подтверждённый yaniv-golan troubleshooting (`OTA upload fails → Not enough free flash → check firmware size <~1MB`) и размером образа glancebox `size-limit.txt = 1 011 696` байт:

**Максимальный размер кастомной прошивки ≈ 1 МБ (≈ 0x100000).**

Поэтому jailbreak-образ намеренно маленький (337 984 Б) — это единственный имидж, который сток пропускает, после чего rescue-bridge снимает лимит.

Размеры сток-образов (~500 КБ) дают запас ~500 КБ — этого хватает на минимальную базу с запасом.

---

## 3. Архитектура стоковой прошивки

### 3.1 Что нашлось в строках

| Слой | Доказательства в бинарнике |
|---|---|
| RTOS | FreeRTOS: `xQueueGenericSend`, `vQueueDelete`, `uxQueueMessagesWaiting`, `xTimerCreate`, `prvProcessTimerOrListTask` |
| WiFi | `esp_wifi_set_channel`, `WIFI_REASON_*` (полный набор 802.11 статус-кодов), `GIFTV` (AP SSID), `Connect WiFi...` |
| TCP/IP | lwIP: `src/include/ClientContext.h`, `src/include/UdpContext.h`, `err_t ClientContext::_connected(tcp_pcb*, err_t)` |
| ФС | **LittleFS**: `lfs_file_open`, `lfs_dir_fetch`, `lfs_mlist_isopen`, `lfs_alloc`, `lfs_cache_validate`, `lfs_dir_get`, `lfs_fs_stat` + `SPIFFS` (fallback/легаси) |
| KV-хранение | `nvs_flash_init` |
| HTTP | `WebServer` (Arduino), `Content-Encoding`, `Cache-Control`, `ETag`, `If-None-Match`, `WWW-Authenticate`, `qop="auth"` |
| Изображения | `image/jpeg`, `image/gif`, `Bad GIF !`, TJpgDec-подобный пайплайн |
| Шрифты | `/Alibaba20.vlw`, `Font file `, `{"font":%d}` — **.vlw = формат шрифта Processing** |
| Прочее | `Deep-Sleep Wake`, `schedule_recurrent_function_us`, `millis() overflow` |

### 3.2 Веб-ресурсы вшиты в код, а не в файловую-partition

В образе лежат **голые gzip-потоки** (magic `1f 8b 08`), которые сервер отдаёт как `/xxx.html.gz`. Найдено и распаковано:

| Offset | Версии | Это |
|---|---|---|
| `0x6a13c` | V9.0.50 | `time.html` (Time Style settings) |
| `0x6aa50` | V9.0.50 | `weather.html` |
| `0x6ba59` | V9.0.50 | `settings.html` (**главная**) |
| `0x6c272` | V9.0.50 | `image.html` (Album) |
| `0x69a5c` | V9.0.46 | `weather.html` |
| `0x6aa72` | V9.0.46 | `settings.html` |
| `0x6b28b` | V9.0.46 | `image.html` |
| `0x6d894` | V9.0.40 | `weather.html` |
| `0x6d570` | V9.0.31 | `weather.html` |

Страница `/update` **не gzip-нутa** — она лежит plaintext'ом в `progmem` на `0x6d2a6`:
```html
<form method='POST' action='' enctype='multipart/form-data'>
    UPDATE!!!<p> 1. Choose firmware file.<p> 2. Click Update.<p> 3. Wait, do nothing.
    Firmware:<br>
    <input type='file' accept='.bin,.bin.gz' name='firmware'>
    <input type='submit' value='Update'>
    <!-- FileSystem input закомментирован в V9.0.50 -->
</form>
```
Ответ: `<META http-equiv="refresh" content="15;URL=/">Update Success! Rebooting...`

Ресурсы `.css`/`.js` (`/css/style.css`, `/js/settings.js`, `/js/image.js`, `/js/weather.js`, `/js/time.js`, `/js/album.js`) в строках присутствуют, но **сами файлы отдаются из LittleFS** — их в app-image нет. Отсюда: **`data/`-partition со статикой и ассетами существует отдельно**.

### 3.3 Механизм OTA

Точного вызова `Update.begin(...)` в строках нет (он компилируется в вызовы, а не в строки), но блок строк Updater.cpp + наличие формы `action=''` (POST на себя же, на `/update`) однозначно указывают:

```
POST /update  multipart/form-data, field "firmware" (.bin | .bin.gz)
  → Upload.handleUpload (Arduino)
  → Update.begin(ESP.getFreeSketchSpace())   // ≈1 MB
  → magic 0xE9 → flash cfg → MD5 → write → Update.end(true)
  → reboot, meta-refresh 15 s
```

Защита: `Unauthenticated Update\n` + `Update: %s\n` + `Update Success: %zu\nRebooting...\n` + `Update was aborted` — строки рядом с `WWW-Authenticate`/`qop=auth`, то есть **OTA закрыт HTTP Digest/Basic Auth** (`qop="auth"`).

> ⚠️ Учётные данные по умолчанию в бинарнике **не найдены** — строк `admin` и `12345678` в образе нет (совпадения вида `123456789abcdef` — это hex-алфавит). Пара `admin`/`12345678`, которая встречается в community-доках, относится к **jailbreak-образу u1pns** (его собственный AP и веб-страница), а не к стоку. В стоке пароль задаёт пользователь на `/settings.html` (`refreshPwd()`, поля «new password» / «repeat new password»); дефолт из образа определить нельзя — см. §8.

---

## 4. Полный HTTP API стока

Собран из распакованных HTML/JS, plaintext-строк и `adrienbrault/geekmagic-hacs` (реверс-инженерный профиль, проверен на живом железе).

### 4.1 Идентификация и состояние

| Метод | Путь | Назначение |
|---|---|---|
| GET | `/v.json` | `{"v":"Ultra-V9.0.50","m":"SmallTV-Ultra"}` — **используется для детекта модели** |
| GET | `/app.json` | текущий режим/приложение |
| GET | `/theme_list.json` | список и состояние тем (auto-switch) |
| GET | `/brt.json` | яркость |
| GET | `/space.json` | `{"total":N,"free":M}` — место в LittleFS |
| GET | `/filelist?dir=` | JSON-лист файлов каталога |
| GET | `/wifi.json` | статус WiFi |
| Basic/Digest Auth | всё кроме статики | учётные данные задаёт пользователь; дефолт в образе не найден (§3.3) |

### 4.2 Конфиг (per-key JSON-файлы)

Каждая настройка — отдельный файл в LittleFS, отдаётся как `{"ключ":значение}`:

```
/city.json     /unit.json     /key.json       /fkey.json    /dst.json
/font.json     /delay.json    /hour12.json    /ntp.json     /day.json
/colon.json    /daytimer.json /timebrt.json   /timecolor.json
/rotation.json /album.json    /w_i.json       /bili.json*   /stock.json*
```
(`*` — только в V9.0.24/V9.0.40, удалены к V9.0.50)

### 4.3 Управление

| Путь | Параметры (из JS) |
|---|---|
| `GET /set?...` | `brt=`, `time_brt=`, `time_brt_en=`, `night_brt=`, `delay=`, `app=`, `theme_select=`, `theme_interval=`, `sw_en=`, `switch_theme=`, `clear=image\|gif`, `page=`, `reboot=1`, `deleteAll=`, `up/down/left/right` |
| `GET /del?name=&dir=` | удалить файл |
| `POST /doUpload?dir=/image/` | multipart-загрузка (поле `file`) |
| `POST /update` | **OTA** |
| `/wifisave` | сохранение SSID/pass (легаси-форма) |
| `/config`, `/update` (ARDUINO routes) | служебные маршруты WiFiManager |

### 4.4 Страницы

`/` , `/index.html.gz` · `/settings.html.gz` (главная) · `/time.html` · `/weather.html` · `/image.html` · `/network.html.gz` · `/update` (plaintext) · `/hotspot-detect.html` (captive portal)

### 4.5 Прочее

- `/start.jpg`, `/image/boot.jpg`, `/image/boot.gif`, `/gif/spaceman.gif`, `/n%s.jpg`, `/%s.jpg`, `/h.jpg`, `/t.jpg` — картинки-ассеты
- `{"aps":[...]}` — скан сетей, `{"list":"%s","sw_en":"%d","sw_i":"%d"}` — тема
- `{****}` — маскирование пароля в ответах

---

## 5. Триаж: база vs. removable

### 5.1 ЯДРО — убрать нельзя

| # | Компонент | Почему база |
|---|---|---|
| K1 | **Bootloader + partition table** (`eagle.flash.4m1m.ld`) | Без него чип не стартует. OTA-лимит 1 MB задаётся здесь |
| K2 | **ESP8266 WiFi STA + AP fallback** | AP `GIFTV` / `192.168.4.1` — единственный способ первичной настройки и спасения. Ручная: «если коннект не удался — вход в AP-режим» |
| K3 | **HTTP-сервер + Basic Auth** | Единственный UI. Авторизация — требование безопасности (сеть!) |
| K4 | **OTA `/update`** (magic→size→MD5→write→`end(true)`) | **Единственный способ вернуть устройство.** Без него любой баг = вскрытие корпуса и UART по pad'ам |
| K5 | **LittleFS mount + info** | Хранит конфиг, загруженные фото, веб-статику |
| K6 | **Файловый менеджер** `/doUpload` `/filelist` `/delete` `/space.json` | «Album» = пользовательские картинки. Это заявленная фича, а не опция |
| K7 | **ST7789V SPI-драйвер** (GPIO 13/14/0/2, invert, mode3, 40 MHz) | Без него чёрный экран |
| K8 | **Backlight PWM (GPIO5, inverted)** | Управление яркостью. Сток допускает 0–255 (UI показывает до 100) |
| K9 | **Построчный рендер кадра 240×240** | 115 KB > 80 KB RAM — обходить нельзя |
| K10 | **JPEG-декодер** (TJpgDec) | Альбом принимает JPG |
| K11 | **Шрифт-движок + .vlw/.glcd** | Минимальный вывод текста/времени |
| K12 | **Watchdog + reboot** | Строки `Hardware Watchdog`, `Software/System restart`; ручная требует reboot |
| K13 | **Часы реального времени (software RTC) + ручной ввод** | База для всего, что показывает время; работает офлайн |

### 5.2 СНЯТЬ МОЖНО — кандидаты на вырезание

| # | Фича | Как узнали | Цена удаления | Риск |
|---|---|---|---|---|
| R1 | **Погода: OpenWeatherMap** | `http://api.openweathermap.org/data/2.5/weather?q=`, `&appid=`, `/onecall`, `https://maps.openweathermap.org/maps/2.0/weather/...` | ~JSON-парсер + HTTPS-клиент | Низкий. Убрать `/weather.html`, `/city.json`, `/key.json`, `/fkey.json`, `/unit.json`, `/dst.json` |
| R2 | **Погода: WeatherAPI** (легаси) | `http://api.weatherapi.com/v1/forecast.json?key=` — **есть в V9.0.24/40, исчезла в V9.0.50** | уже удалена вендором | Нет |
| R3 | **Погода: Open-Meteo** | `http://api.open-meteo.com/v1/forecast?latitude=&longitude=&daily=temperature_2m_max,temperature_2m_min,weathercode&forecast_days=3&timezone=auto` — **добавлена в V9.0.50** | тот же HTTP-клиент | Низкий |
| R4 | **Worldtime API** | `http://worldtimeapi.org/api/timezone/UTC` (V9.0.24/40) → удалён | — | Нет |
| R5 | **Темы + Auto Switch** | `/theme_list.json`, `{"list":"%s","sw_en":"%d","sw_i":"%d"}`, `theme_select=`, `theme_interval=`, `switch_theme=`. 7 режимов: Weather Clock Today / Forecast / Photo Album / Time 1..3 / Simple Weather Clock | ~FreeRTOS-таймер ротации + ветвление рендера | Средний: трогает главный цикл. Оставить фиксированный режим «Album + часы» |
| R6 | **GIF-плеер** | `/gif/spaceman.gif`, `/image/spaceman.gif`, `Bad GIF !`, `clear=gif`, `image/gif` | AnimatedGIF-декодер (самый тяжёлый легаси-код на 80 KB RAM) | Низкий при отказе от анимаций. Экономия заметная |
| R7 | **NTP + timezone + DST** | `pool.ntp.org`, `ntp.sjtu.edu.cn`, `asia.pool.ntp.org`, `Europe/Moscow`, `America/New_York`, `Asia/Shanghai`, `buildTimezoneOptions()`, `tz_offset`, `{"ntp":"%s"}`, `/dst.json`, `is_dst`, `summer_start/end` | SNTP-клиент + tz-таблица (багажно для 80 KB) | Средний: часы уходят в ручной ввод / RTC. Нужен fallback |
| R8 | **Stock / Crypto** | `/stock.json`, `/bili.json` — **только V9.0.24/40, удалены к V9.0.50** | уже нет | Нет |
| R9 | **Home Assistant / внешний API** | В **стоке отсутствует**: нет `Authorization`/`Bearer`/`ha`/`token`/webhook-строк. Интеграция делается **снаружи** (`geekmagic-hacs` ходит на `/set`, `/doUpload`, `/brt.json`) | **Нечего удалять** | Нет |
| R10 | **Captive portal** | `/hotspot-detect.html` | ~1 обработчик | Низкий, если AP используется только для setup |
| R11 | **Night Mode / daytimer / timebrt** | `time_brt_en`, `night_brt`, `/daytimer.json`, `/timebrt.json`, `Night Brt: %d%%`, `Night mode is ON` | таймер + сравнение часов | Средне-низко: удобно оставить, дёшево |
| R12 | **Экран загрузки BOOT** | `/image/boot.jpg`, `/image/boot.gif`, `BOOT` | косметика | Нет |
| R13 | **`/start.jpg`, `/h.jpg`, `/t.jpg`, `/n%s.jpg`** | временные кадры рендера (погода/часы) | привязаны к R1/R5 | Следуют за родителями |
| R14 | **Deep Sleep** | `Deep-Sleep Wake` | не нужен от USB-C | Нет |

### 5.3 Целиком removable-стек

Удаление R1+R3+R6+R7+R8 ⇒ уходит **весь исходящий HTTPS/JSON-слой, кроме локального HTTP-сервера**. Остаётся полностью offline-устройство: WiFi нужен только для веб-консоли и загрузки картинок.

---

## 6. Дифференциал версий (что реально менялось)

### V9.0.24 → V9.0.50

**Убрано:**
- `api.weatherapi.com` → заменён на Open-Meteo
- `worldtimeapi.org`
- `/stock.json`, `/bili.json` (крипто/биржа)
- `/timecolor2.json`, `/daytimer.json` (часть переехала)
- plaintext-ответ `Update Success! Rebooting...` → переформатирован

**Добавлено:**
- `api.open-meteo.com` + `&daily=temperature_2m_max,temperature_2m_min,weathercode&forecast_days=3&timezone=auto`
- `/fkey.json` (второй ключ погоды), `/rotation.json`
- Раздельные страницы `/time.html`, `/weather.html`, `/image.html`, `/settings.html` (было меньше)
- `tz_offset`, полноценный tz-селектор (`buildTimezoneOptions()`), `{"ntp":"%s"}`
- `Bad GIF !`, `/image/spaceman.gif`
- Сообщения о причине рестарта (`Power On`, `Software Watchdog`, `Hardware Watchdog`, `Deep-Sleep Wake`, `External System`)

### V9.0.40 → V9.0.46 → V9.0.50

- **V9.0.40 → V9.0.46:** практически идентичны (1 уникальная строка). Изменения бинарные, не функциональные.
- **V9.0.46 → V9.0.50:** **+8 строк** — `/time.html`, `tz_offset`, `uclose`, плюс мусор. То есть **V9.0.46→V9.0.50 = добавлена страница настроек времени + поддержка смещения TZ**.

### Практический вывод по версиям

Все пять образов структурно одинаковы: один и тот же SDK, одна архитектура, те же эндпоинты. **Версия почти ничего не меняет для цели «вырезать лишнее»** — брать стоит V9.0.50 как самый свежий эталон поведения API, но ожидать от него новых возможностей не стоит.

---

## 7. Рекомендация: резать не сток, а строить своё

### 7.1 Почему нельзя вырезать из стока

1. **Исходников нет.** `GeekMagicClock/smalltv-ultra` = только `.bin` + PDF-мануалы. Issues #40, #157, #90, #126, #250 с просьбой открыть код — все без ответа годами. Лицензии в репо нет.
2. Патчинг бинаря под Xtensa (LX106) = ручная перекомпиляция, без дизассемблированного графа потока это нежизнеспособно.
3. Даже если бы можно было — выигрыш нулевой: вместо 500 КБ получилось бы 400 КБ непатчуемого артефакта.

### 7.2 Готовые открытые базы (все под ту же плату)

| Проект | Стек | Что даёт | Лицензия |
|---|---|---|---|
| **`robinlanger/glancebox`** ⭐31 | PlatformIO `espressif8266@4.2.1`, board `esp12e`, TFT_eSPI 2.5.43, WiFiManager 2.0.17, LittleFS, `4m1m` | **Максимально близкая к нашей «базе»**: display + frame client + loop player + portal + web_ui + safe_mode + boot-loop guard. Лимит `size-limit.txt = 1 011 696` | OSS (LICENSE в репо) |
| **`Times-Z/GeekMagic-Open-Firmware`** ⭐183 | PlatformIO `esp12e`, Arduino_GFX, AnimatedGIF, ArduinoJson 7, LittleFS, `4m2m` | Полноценная замена: `src/{boot,config,dashboard,display,ntp,web,wireless}`, REST API со swagger.yml, Bearer-token auth, GIF-upload, OTA `U_FLASH`/`U_FS` | OSS |
| **`bvweerd/geekmagic-tv-esp8266`** ⭐74 | TFT_eSPI + WiFiManager + ArduinoJson + TJpg_Decoder + NTPClient, LittleFS | Самый «чистый» стартер под exact hardware; документированные `API.md`, `ARCHITECTURE.md`, `FLASHING.md` (UART 6-pin коннектор) | OSS |
| **`u1pns/smalltv-ultra`** | свой | **Jailbreak-bridge 337 984 Б** — единственный имидж, который сток точно пропускает, + docs по recovery | LGPL-2.1 (упомянута) |
| **`yaniv-golan/smalltv-ultra-skill`** | docs | Лучшая справочная база: `custom-firmware-guide.md`, `device-reference.md`, `alternative-firmware-guide.md` | OSS |
| **ESPHome `devices.esphome.io/devices/geekmagic-ultra`** | ESPHome | Канонический pinout + reference YAML; LVGL **не поддерживается** (мало памяти) | OSS |
| **`adrienbrault/geekmagic-hacs`** ⭐525 | Python/aiohttp | Эталонный клиент стокового API (работает **без перепрошивки**) | OSS |

### 7.3 Рекомендуемая архитектура минимальной прошивки

```
env: ultra
  platform   = espressif8266@4.2.1
  board      = esp12e
  framework  = arduino
  ldscript   = eagle.flash.4m1m.ld      ← держит OTA-лимит 1 MB
  filesystem = littlefs

Модули (только ядро §5.1):
  hw/st7789.*        init + push-frame (строчный рендер, invert, BL PWM GPIO5)
  fs/store.*         LittleFS begin/format/info + config get/set
  net/wifi.*         STA + авто-retry → AP "GIFTV" fallback + captive portal
  net/http.*         WebServer + BasicAuth(обязательный, user/set-pass) + ETag/gzip
  net/ota.*          POST /update → Update.begin(FreeSketchSpace)/write/end(true)
  ui/album.*         /doUpload /filelist /delete /space.json + JPEG draw
  ui/clock.*         software RTC + ручной ввод (/time.html)
  www/*.gz           index/settings/image/network/update + css/js (в data/)

Нет: погода, темы, GIF, NTP/tz/dst, HA, deep sleep, boot gif.
```

**Обязательные меры безопасности, которых нет в стоке:**
- **Принудительная установка пароля при первом входе** — в стоке пароль задаётся пользователем, но дефолт неизвестен и, судя по мануалу, слабый или отсутствует.
- Проверка `Host`-заголовка на POST-маршрутах (защита от DNS-rebinding) — glancebox это делает через `checkAccess()`, сток — нет.
- `Origin`-проверка на `/update`.

**Safety-net, который обязательно копировать из glancebox:** `safe_mode.cpp` + boot-loop guard (`GB_CRASH_TEST` env) — если новая прошивка падает на старте, устройство должно само уйти в режим «только `/update`», иначе единственный выход — разбор корпуса.

### 7.4 Порядок действий

1. **Полный дамп флеша до любых экспериментов** (из мануала u1pns):
   `esptool.py read_flash 0x0 0x400000 backup.bin` — через UART-pad'ы (`3V3 GND TXD0 RXD0 GPIO0 RST`, GPIO0→GND при подаче питания). Без копии сток восстановить будет нечем.
2. Сверить MD5 скачанных образов с таблицей §2.1 (отключить антивирус) — убедиться, что локальные файлы чистые.
3. Взять за основу **glancebox** (наиболее точное совпадение с целевой «базой») или **bvweerd** (минимальный, лучше документирован).
4. Собрать, проверить `size < 1 011 696`, залить через сток `/update`.
5. Если сток откажет — сначала jailbreak-bridge (337 984 Б), потом основную прошивку через него.

---

## 8. Открытые вопросы

| Вопрос | Статус | Как закрыть |
|---|---|---|
| Реальная partition table стока | **не подтверждена** — оценена как `4m1m` по косвенным признакам (flash cfg `0xF0`, лимит 1 MB, размер образа) | Распаковать `backup.bin` (шаг 8.1) и прочитать `0x1000`/`0x8000` |
| Где живут `/css/*`, `/js/*` | Строки есть, файлы в app-image **не найдены** → почти наверняка LittleFS-`data/` | Смونتровать `backup.bin` через `lkml`/`littlefs-python` |
| 9 MD5-строк в V9.0.50 (`0x07a75f…0x07a867`, шаг 33 Б) | Список хэшей ассетов (boot gif/jpg, шрифты?) — содержимое **не совпало** ни с одним локальным файлом | Распаковать LittleFS из дампа и сверить |
| Точный JPEG-декодер | Кандидаты: `TJpgDec` (bstokoff) / `tjpgd` (glancebox lib) | Дизассемблировать region `0x006000–0x006b000` |
| Формат `.vlw` | Processing font format; в стоке `/Alibaba20.vlw` + `/font.json` | Сравнить с дампом LittleFS |
| Прокси-эндпоинты `w_u/t_u/p_u` | Строки `{"w_u":"%s","t_u":"%s","p_u":"%s"}` — кастомные URL для weather/time/… ? | Живой запрос к устройству |
| Логин/пароль авторизации стока | Строк `admin`/`12345678` в образе нет; есть только `WWW-Authenticate`, `qop="auth"` и UI смены пароля | Запросить `/update` без авторизации на живом устройстве → прочитать `realm`; либо вытащить конфиг из дампа LittleFS |
| Serial pads | `3V3 GND TXD0 RXD0 GPIO0 RST` — u1pns явно пишет *«this has not been verified by this project»* | Осмотреть плату |

---

## 9. Использованные источники

**Локально (`E:/z/Home/dev/gm_for_mp`):**
- `Ultra-V9.0.{24,26,31,40,46,50}/FW-Smalltv-Ultra-V9.0.*.bin` — анализ заголовков, entropy scan, strings, распаковка gzip-блобов
- `Latest GeekMagic SmallTV-Ultra User Manual V9.0.30.pdf` — текст (§1.1, §1.2, §1.3, §2, §3, §4)
- `Please read me before update !!!.txt` — предупреждение про антивирус
- `README.md` — ложная инструкция про «merge bin files»
- Артефакты анализа: `E:/tmp/fw/{strings_v24,str_FW-Smalltv-Ultra-V9.0.*,diff_clean,diff40_50}.txt`, `E:/tmp/fw/html/*.html`

**Внешние:**
- [GeekMagicClock/smalltv-ultra](https://github.com/GeekMagicClock/smalltv-ultra) — официальный (бинарики, issue #40 о исходниках)
- [adrienbrault/geekmagic-hacs](https://github.com/adrienbrault/geekmagic-hacs) — `profiles.py`, `device.py`, `const.py`: протокол и детект модели
- [yaniv-golan/smalltv-ultra-skill](https://github.com/yaniv-golan/smalltv-ultra-skill) — `device-reference.md`, `custom-firmware-guide.md`
- [u1pns/smalltv-ultra](https://github.com/u1pns/smalltv-ultra) — `docs/00-introduction.md`, `docs/01-jailbreak.md`, `docs/04-recovery.md`, `firmware/jailbreak/manifest.json`
- [robinlanger/glancebox](https://github.com/robinlanger/glancebox) — `firmware/platformio.ini`, `src/web_ui.cpp`, `size-limit.txt`
- [Times-Z/GeekMagic-Open-Firmware](https://github.com/Times-Z/GeekMagic-Open-Firmware) — `platformio.ini`, `readme.md`, `src/web/Api.cpp`
- [bvweerd/geekmagic-tv-esp8266](https://github.com/bvweerd/geekmagic-tv-esp8266) — `platformio.ini`, `API.md`, `FLASHING.md`
- [ncridlig/esphome-smalltv-ultra](https://github.com/ncridlig/esphome-smalltv-ultra) — `ultratv.yaml` (pinout)
- [ESPHome Devices: GeekMagic SmallTV Ultra](https://devices.esphome.io/devices/geekmagic-ultra/)
- [esphome config.yaml](https://github.com/esphome/devices.esphome.io/blob/main/src/docs/devices/geekmagic-ultra/config.yaml)
